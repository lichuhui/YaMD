/* Interaction cases for the shell and the editing canvas (L3), from loops 3 to
 * 5 and 10 of docs/06 §6.5.1: the frame runs, typed text reaches the canvas,
 * the canvas draws it, and a backspace takes it away again.
 */
#include "test.h"

#include "app/cli.h"
#include "core/cmd.h"
#include "fixtures/fixture_doc.h"
#include "fixtures/fixture_window.h"
#include "shell/app.h"
#include "shell/shell.h"
#include "shell/ui_cui.h"
#include "service/i18n.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#endif

/* Three frames of a headless shell, as docs/06 §6.5.1 loop 3 asks. */
static void case_three_frames(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_shell shell;
    yamd_shell_frame frame;
    yamd_doc doc;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_shell_init(&shell);
    yamd_fixture_doc_from(&doc, "");
    memset(&frame, 0, sizeof frame);
    frame.doc = &doc;
    frame.title = "Untitled";

    for (i = 0; i < 3; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_shell_build(&shell, ui, &frame);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(shell.frames_built, 3);
    /* The canvas was laid out: the menu bar and status bar left it room. */
    YAMD_CHECK(shell.canvas_w > 0);
    YAMD_CHECK(shell.canvas_h > 0);
    YAMD_CHECK(shell.canvas_w <= 800);
    YAMD_CHECK(shell.canvas_h <= 600);

    yamd_shell_free(&shell);
    yamd_ui_destroy(ui);
    yamd_fixture_doc_dispose(&doc);
}

/* Typing 你好 draws 你好 (loop 4). */
static void case_type_draws_text(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    yamd_doc_set_path(&app.doc, "/notes.md");
    /* The source view is the one that draws text runs: the rendered view paints
     * pixels into the canvas, so "was this string drawn" has nothing to look at
     * there (TC-WYS-020 asks the rendered view its own question). */
    app.shell.render = 0;

    yamd_ui_begin(ui, 1.0f / 60.0f);
    yamd_ui_push_text(ui, "你好");
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);

    YAMD_CHECK_INT(app.doc.len, 6);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "你好");
    /* The text was handed to the canvas to draw. */
    YAMD_CHECK(yamd_ui_drew_text(ui, "你好"));
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK(yamd_ui_drew_text(ui, "你好"));

    /* The view holds a picture in the ui's context, so it goes first: a view
     * freed after the context it painted into destroys an id that no longer
     * names anything. */
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Backspace removes the last character (loop 5). */
static void case_backspace_removes(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 0; /* text runs, not pixels: see TC-SHELL-002 */
    yamd_ui_begin(ui, 1.0f / 60.0f);
    yamd_ui_push_text(ui, "ab");
    yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);

    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a");
    YAMD_CHECK(yamd_ui_drew_text(ui, "a"));
    YAMD_CHECK_FALSE(yamd_ui_drew_text(ui, "ab"));

    /* The view holds a picture in the ui's context, so it goes first: a view
     * freed after the context it painted into destroys an id that no longer
     * names anything. */
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* The title is the file's base name (loop 6). */
static void case_title_from_path(void) {
    yamd_app app;
    const char *argv[] = { "yamd", "/tmp/readme.md", NULL };
    yamd_cli cli = yamd_cli_parse(2, (char **)argv);
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_app_start(&app, cli.path), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "readme.md - YaMD");
    YAMD_CHECK(strstr(yamd_app_title(&app), "readme.md") != NULL);
    yamd_app_free(&app);
}

/* A new document has a title too, so the window is never nameless. */
static void case_title_untitled(void) {
    yamd_app app;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "Untitled - YaMD");
    yamd_app_free(&app);
}

/* The minimum working flow through the canvas: type one character, save, and
 * the file has exactly one more byte (loop 10, TC-INFRA-007's interaction
 * half). */
static void case_type_and_save(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *text;
    size_t len = 0;
    char dir[512], path[600];
    FILE *f;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/flow.md", dir);
    f = fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (f) { fputs("# hello\n", f); fclose(f); }

    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    YAMD_CHECK_INT(app.doc.len, 8);
    /* Opening leaves the caret at the top (service/file.c). This case is about
     * "type, then save writes the byte", so it says where it types. */
    yamd_doc_to_end(&app.doc);

    yamd_ui_begin(ui, 1.0f / 60.0f);
    yamd_ui_push_text(ui, "x");
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(app.doc.len, 9);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK_INT(app.doc.modified, 0);

    {
        FILE *r = fopen(path, "rb");
        char buf[64];
        len = r ? fread(buf, 1, sizeof buf, r) : 0;
        if (r) fclose(r);
        YAMD_CHECK_INT(len, 9);
        if (len == 9) YAMD_CHECK_MEM(buf, "# hello\nx", 9);
    }

    /* The view holds a picture in the ui's context, so it goes first: a view
     * freed after the context it painted into destroys an id that no longer
     * names anything. */
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    (void)text;
    yamd_test_temp_cleanup(dir);
}

/* A mixed newline file keeps its style after a save (NFR-COMPAT-009's M0
 * slice). */
static void case_newline_preserved(void) {
    char dir[512], path[600];
    FILE *f;
    yamd_app app;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/crlf.md", dir);
    f = fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (f) { fputs("a\r\nb\r\nc\r\n", f); fclose(f); }
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    YAMD_CHECK_INT(app.doc.eol, YAMD_EOL_CRLF);
    yamd_app_free(&app);
    yamd_test_temp_cleanup(dir);
}


/* The caret at the end of a document that ends with a break: the break is not
 * drawn, but the caret still belongs at the end of the last line (M1 line
 * index integration). */
static void case_caret_at_trailing_break(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_shell shell;
    yamd_shell_frame frame;
    yamd_doc doc;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_shell_init(&shell);
    /* About the source view's own line grid; the rendered view has no lines. */
    shell.render = 0;
    YAMD_CHECK(yamd_fixture_doc_from(&doc, "a\n"));
    doc.caret = doc.len;
    doc.anchor = doc.len;
    memset(&frame, 0, sizeof frame);
    frame.doc = &doc;
    frame.title = "Untitled";

    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_shell_build(&shell, ui, &frame);
    yamd_ui_end(ui);

    YAMD_CHECK_INT(shell.editor.line_count, 1);
    YAMD_CHECK_NEAR(shell.editor.caret_y, shell.editor.padding, 0.01);
    YAMD_CHECK(shell.editor.caret_x > shell.editor.padding);

    yamd_shell_free(&shell);
    yamd_ui_destroy(ui);
    yamd_fixture_doc_dispose(&doc);
}

/* ---- the window's own input (docs/04 §4.3) ------------------------------
 *
 * A headless context is fed through yamd_ui_push_*, which is what TC-SHELL-002
 * and the rest use. A window is not: the platform calls cui_input_key and
 * cui_input_scroll, and the adapter has to turn those into the same queue. That
 * link is what these two cases test, from the platform's entry point down. */

/* Counts what the dispatch loop offered it, and declines everything. Used by
 * TC-SHELL-009 to check that a refused key goes back to CUI once, not into the
 * queue again - the loop must end after that pass. */
typedef struct dispatch_count {
    int seen;
} dispatch_count;

static int count_and_refuse(void *user, const yamd_ui_event *ev) {
    dispatch_count *dc = (dispatch_count *)user;
    (void)ev;
    dc->seen++;
    return 0;
}

/* TC-SHELL-009: a press in the window is one queued event, and it is the
 * canvas's, not CUI's. Both halves matter: a capture that queued the key
 * without stopping CUI would edit the document twice from one press, and one
 * that stopped it without queueing would swallow the key. */
static void case_window_key(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    yamd_doc_set_path(&app.doc, "/w.md");

    /* Two frames: the first submits the canvas and asks for the keyboard, the
     * second is the one CUI sees it focused in. */
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    yamd_ui_begin(ui, 1.0f / 60.0f);
    yamd_ui_push_text(ui, "ab");
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "ab");

    /* The platform's own entry point, which the window backend calls. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_BACKSPACE, true, 0);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 1);
    /* The capture took it: CUI's key state never saw the press. */
    YAMD_CHECK_FALSE(cui_key_down(yamd_ui_ctx(ui), CUI_KEY_BACKSPACE));
    /* A release is not a second press. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_BACKSPACE, false, 0);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 1);

    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a");

    /* A modifier on its own is not a key the canvas takes: CUI keeps the
     * modifier state from it, which is what a shortcut is read against. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_NONE, true, CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    YAMD_CHECK_INT(cui_key_mods(yamd_ui_ctx(ui)) & CUI_MOD_SHIFT, CUI_MOD_SHIFT);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_NONE, false, 0);

    /* A key the canvas declines goes back to CUI as the window named it, and
     * only once: the dispatch loop ends after that one pass. A letter is the
     * case - the editor has no binding for it, so a refusing route leaves it to
     * CUI, which is what menu shortcuts rely on. */
    {
        dispatch_count dc;
        dc.seen = 0;
        cui_input_key(yamd_ui_ctx(ui), CUI_KEY_A, true, 0);
        YAMD_CHECK_INT(yamd_ui_pending_events(ui), 1);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        yamd_ui_dispatch(ui, count_and_refuse, &dc);
        /* One press is one event: a capture that takes its own injection back
         * would offer it again and again until the queue filled. */
        YAMD_CHECK_INT(dc.seen, 1);
        YAMD_CHECK(cui_key_pressed(yamd_ui_ctx(ui), CUI_KEY_A));
        yamd_ui_end(ui);
        YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    }

    /* A canvas that does not hold the keyboard does not take the key: it is the
     * menu bar's, and CUI is the one that acts on it. */
    cui_focus_id(yamd_ui_ctx(ui), 0);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_ENTER, true, 0);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    YAMD_CHECK(cui_key_down(yamd_ui_ctx(ui), CUI_KEY_ENTER));

    /* The app first: the view can hold a picture in the context that made it. */
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-SHELL-010: the wheel over the canvas is one queued event, and the reading
 * view scrolls by it; a wheel over the status bar is not the canvas's and
 * leaves the document where it was. The amount is the route's three lines of
 * body text - the number a reader feels as one notch. */
static void case_window_wheel(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char text[8192];
    size_t used = 0;
    double before, after, line;
    float cx, cy, outside;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    yamd_doc_set_path(&app.doc, "/long.md");
    for (i = 0; i < 40; i++) {
        int n = snprintf(text + used, sizeof text - used, "## section %d\n\nbody %d\n\n", i, i);
        if (n <= 0 || used + (size_t)n >= sizeof text) break;
        used += (size_t)n;
    }
    yamd_doc_free(&app.doc);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, text, used));
    /* The window opens on the rendered view; this case is about its wheel. */
    YAMD_CHECK_INT(app.shell.render, 1);

    for (i = 0; i < 3; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK(app.shell.canvas_w > 0.0f);
    YAMD_CHECK(app.shell.canvas_h > 0.0f);
    /* The document is taller than what the canvas shows, or a notch would have
     * nowhere to go and the case would prove nothing. */
    YAMD_CHECK(yamd_doc_view_total_height(&app.shell.view) > (double)app.shell.canvas_h);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), 0.0, 0.01);

    cx = app.shell.canvas_x + app.shell.canvas_w * 0.5f;
    cy = app.shell.canvas_y + app.shell.canvas_h * 0.5f;
    /* One notch forward: the wheel turned *toward* the reader, which every
     * platform reports as a negative delta (WM_MOUSEWHEEL's negative zDelta,
     * X11's Button5, GLFW's negative yoffset) and which every reader expects to
     * move the document forward. The sign here is not this case's opinion: it
     * is what the backends send, and CUI's own editor writes `sy -= dy * line`
     * against the same number. */
    cui_input_mouse_move(yamd_ui_ctx(ui), cx, cy);
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, -1.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);

    before = yamd_doc_view_scroll_y(&app.shell.view);
    line = (double)app.shell.view.layout.font_size * (double)app.shell.view.layout.line_height;
    YAMD_CHECK(before > 0.0);
    YAMD_CHECK_NEAR(before, 3.0 * line, 0.5);
    if (before <= 0.0 || line <= 0.0) {
        yamd_test_note("canvas %.0fx%.0f, line %.2f, offset after one notch %.2f",
                       app.shell.canvas_w, app.shell.canvas_h, line, before);
    }

    /* One notch back (away from the reader) returns to the top. This is the
     * check that holds the sign to the wheel's: a route that always adds three
     * lines passes the check above and fails here. */
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, 1.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), 0.0, 0.5);

    /* The status bar is not the canvas: the wheel there is CUI's and the
     * document does not move. */
    outside = app.shell.canvas_y + app.shell.canvas_h + 8.0f;
    if (outside > 599.0f) outside = 599.0f;
    after = yamd_doc_view_scroll_y(&app.shell.view);
    cui_input_mouse_move(yamd_ui_ctx(ui), cx, outside);
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, -1.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), after, 0.01);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* The y a text run was drawn at this frame; 0 when it was not drawn at all. */
static int run_at(const yamd_ui *ui, const char *needle, float *y) {
    const yamd_ui_text_run *runs;
    int n = 0, i;
    runs = yamd_ui_text_runs(ui, &n);
    for (i = 0; i < n; i++) {
        if (strstr(runs[i].text, needle)) {
            if (y) *y = runs[i].y;
            return 1;
        }
    }
    return 0;
}

/* TC-SHELL-011: the view a window opens in - the source - scrolls with the
 * wheel, and a frame lays out the windowful, not the file. The offset is the
 * canvas's, so the check is on it and on where the lines landed; the caret
 * follows only when it moved, or the first notch would undo itself. */
static void case_source_wheel(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char text[4096];
    size_t used = 0;
    float step, y0 = 0.0f, y1 = 0.0f, last_y = 0.0f, cx, cy, before;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    yamd_doc_set_path(&app.doc, "/long.md");
    for (i = 0; i < 200; i++) {
        int n = snprintf(text + used, sizeof text - used, "row %03d\n", i);
        if (n <= 0 || used + (size_t)n >= sizeof text) break;
        used += (size_t)n;
    }
    yamd_doc_free(&app.doc);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, text, used));
    /* Source mode is a menu away, and this case is about its wheel. */
    app.shell.render = 0;

    for (i = 0; i < 3; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK(app.shell.canvas_w > 0.0f);
    YAMD_CHECK(app.shell.canvas_h > 0.0f);
    /* Taller than the canvas, or a notch would have nowhere to go. */
    YAMD_CHECK(app.shell.editor.total_height > app.shell.canvas_h);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 0.0, 0.01);
    YAMD_CHECK_INT(app.shell.editor.first_line, 0);
    /* 200 lines in the document, a windowful in `lines[]`: a frame's cost
     * follows the screen, not the file (docs/01 NFR-PERF-006). */
    YAMD_CHECK(app.shell.editor.line_count > 0);
    YAMD_CHECK(app.shell.editor.line_count < 60);
    YAMD_CHECK(yamd_ui_drew_text(ui, "row 000"));
    YAMD_CHECK(!yamd_ui_drew_text(ui, "row 199"));
    step = app.shell.editor.font_size * app.shell.editor.line_height;
    YAMD_CHECK(run_at(ui, "row 000", &y0));
    YAMD_CHECK_NEAR(y0, app.shell.canvas_y + app.shell.editor.padding, 0.01);

    cx = app.shell.canvas_x + app.shell.canvas_w * 0.5f;
    cy = app.shell.canvas_y + app.shell.canvas_h * 0.5f;
    cui_input_mouse_move(yamd_ui_ctx(ui), cx, cy);
    /* One notch forward (the wheel toward the reader, a negative delta): three
     * lines up and out of the top. */
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, -1.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 3.0 * step, 0.5);
    YAMD_CHECK(run_at(ui, "row 000", &y1));
    YAMD_CHECK_NEAR(y0 - y1, 3.0 * step, 0.5);
    YAMD_CHECK(app.shell.editor.line_count < 60);

    /* A notch back returns to the top, and a second one there does not push the
     * offset below zero: both ends are clamped where the wheel asked. */
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, 1.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 0.0, 0.5);
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, 1.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 0.0, 0.01);

    /* Far past the end in one frame: the offset stops with the last line on the
     * bottom edge, and the caret - still on line 1 - is left off screen instead
     * of dragging the view back. */
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, -100.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y,
                    app.shell.editor.total_height - app.shell.canvas_h, 0.5);
    YAMD_CHECK(yamd_ui_drew_text(ui, "row 199"));
    YAMD_CHECK(run_at(ui, "row 199", &last_y));
    YAMD_CHECK(last_y >= app.shell.canvas_y);
    YAMD_CHECK(last_y + step <= app.shell.canvas_y + app.shell.canvas_h + 0.5f);
    YAMD_CHECK(app.shell.editor.caret_y < 0.0f);
    before = app.shell.editor.scroll_y;
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, -1.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, before, 0.01);

    /* The caret moving is what moves the view, and it moves it back to the
     * caret's line - the same offset, another reason to change it. The caret
     * is above the canvas here, so the branch that answers for "above" is the
     * one that runs; RIGHT is also the key that used to move the caret and be
     * handed on to CUI as unhandled. */
    YAMD_CHECK(app.shell.editor.caret_y < 0.0f);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_RIGHT, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK(app.shell.editor.caret_y >= 0.0f);
    YAMD_CHECK(app.shell.editor.scroll_y < before);

    /* And the other end: Ctrl+END puts the caret on the last line, below the
     * canvas, and the offset follows it there. Plain END is the end of the
     * caret's own line (TC-SHELL-018), which is why the document's end needs the
     * modifier. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_END, true, CUI_MOD_CTRL);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)app.doc.len);
    YAMD_CHECK(app.shell.editor.caret_y >= 0.0f);
    YAMD_CHECK(app.shell.editor.caret_y + step <= app.shell.canvas_h + 0.5f);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* A real window whose frame callback is the app's, as `window_frame` in
 * main.c is: CUI runs the frame, the app only builds inside it. */
typedef struct real_wheel_user {
    yamd_app app;
    yamd_ui *ui;
    int frames;
} real_wheel_user;

static void build_real_wheel_frame(cui_ctx *ctx, void *user) {
    real_wheel_user *u = (real_wheel_user *)user;
    u->ui = u->ui ? u->ui : yamd_ui_create_for_ctx(ctx);
    if (!u->ui) return;
    (void)yamd_app_frame(&u->app, u->ui);
    u->frames++;
}

/* A wheel the way the window system delivers one: the message a mouse sends,
 * posted so the platform's own pump is what calls `cui_input_scroll`. Going
 * through `cui_input_scroll` by hand would skip the half of the path this case
 * exists for - the message and the pump. */
static int post_wheel(void *native, int delta) {
#if defined(_WIN32)
    if (!native) return 0;
    return PostMessageW((HWND)native, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)delta), 0) != 0;
#else
    (void)native;
    (void)delta;
    return 0;
#endif
}

/* TC-SHELL-012: the same notch through a real window - creation, the platform's
 * queue, the renderer and presentation instead of the headless context. This is
 * the case the notes kept calling "hand-checked", because everything up to here
 * ran on a context the test made itself.
 *
 * Both views are driven: the one the window opens on, and the source view a
 * menu keystroke away. The branch that picks between them is headless territory
 * (TC-SHELL-010/011), but "the notch arrives at all" is the window's, and a
 * wheel that works in one mode and not the other is exactly the symptom this
 * case exists for. */
static void case_real_window_wheel(void) {
    cui_app *win;
    real_wheel_user u;
    char text[4096];
    size_t used = 0;
    float step, cx, cy, after;
    double before, step_d;
    int i, ran = 0;

    if (!yamd_fixture_window_available()) {
        yamd_test_note("no window could be created on this machine");
        return;
    }
    win = yamd_fixture_window_open("YaMD wheel window", 900, 620);
    YAMD_CHECK(win != NULL);
    if (!win) return;

    memset(&u, 0, sizeof u);
    yamd_app_init(&u.app);
    yamd_doc_set_path(&u.app.doc, "/long.md");
    /* A blank line between rows, so each one is its own paragraph. Without it
     * the 200 lines are one paragraph — correct Markdown, but it wraps into 14
     * display lines and the document ends up shorter than the canvas, leaving
     * the wheel nothing to do. */
    for (i = 0; i < 200; i++) {
        int n = snprintf(text + used, sizeof text - used, "row %03d\n\n", i);
        if (n <= 0 || used + (size_t)n >= sizeof text) break;
        used += (size_t)n;
    }
    yamd_doc_free(&u.app.doc);
    YAMD_CHECK(yamd_doc_set_text(&u.app.doc, text, used));

    ran = yamd_fixture_window_step(win, 3, build_real_wheel_frame, &u);
    YAMD_CHECK_INT(ran, 3);
    YAMD_CHECK(u.ui != NULL);
    YAMD_CHECK(u.app.shell.canvas_h > 0.0f);
    /* The window opens on the rendered view (docs/03 §3.1). */
    YAMD_CHECK_INT(u.app.shell.render, 1);
    YAMD_CHECK(yamd_doc_view_total_height(&u.app.shell.view) > (double)u.app.shell.canvas_h);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&u.app.shell.view), 0.0, 0.01);
    if (!u.ui) {
        yamd_app_free(&u.app);
        cui_app_destroy(win);
        return;
    }

    /* One notch forward, with the pointer over the canvas. The wheel message
     * carries no position (Windows reports only the delta), so the pointer has
     * to be moved first - which is also what a person does. */
    step_d = (double)u.app.shell.view.layout.font_size *
             (double)u.app.shell.view.layout.line_height;
    cx = u.app.shell.canvas_x + u.app.shell.canvas_w * 0.5f;
    cy = u.app.shell.canvas_y + u.app.shell.canvas_h * 0.5f;
    cui_input_mouse_move(cui_app_ui(win), cx, cy);
    if (!post_wheel(cui_app_native_window(win), -120)) {
        yamd_test_note("no native wheel message on this platform");
        yamd_app_free(&u.app);
        yamd_ui_destroy(u.ui);
        cui_app_destroy(win);
        return;
    }
    ran = yamd_fixture_window_step(win, 1, build_real_wheel_frame, &u);
    YAMD_CHECK_INT(ran, 1);
    before = yamd_doc_view_scroll_y(&u.app.shell.view);
    YAMD_CHECK_NEAR(before, 3.0 * step_d, 0.5);
    if (before <= 0.0) {
        yamd_test_note("real window (rendered): canvas %.0fx%.0f, one notch moved %.2f points",
                       u.app.shell.canvas_w, u.app.shell.canvas_h, before);
    }

    /* One notch, not one per frame: the delta was consumed where it was taken,
     * so a frame with no input leaves the offset alone. */
    ran = yamd_fixture_window_step(win, 2, build_real_wheel_frame, &u);
    YAMD_CHECK_INT(ran, 2);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&u.app.shell.view), before, 0.01);

    /* The other view, through the same pump: a mode switch is one flag, and the
     * wheel has to reach whichever view that flag names. */
    u.app.shell.render = 0;
    ran = yamd_fixture_window_step(win, 2, build_real_wheel_frame, &u);
    YAMD_CHECK_INT(ran, 2);
    YAMD_CHECK(u.app.shell.editor.total_height > u.app.shell.canvas_h);
    YAMD_CHECK_NEAR(u.app.shell.editor.scroll_y, 0.0, 0.01);

    step = u.app.shell.editor.font_size * u.app.shell.editor.line_height;
    /* A negative zDelta is the wheel toward the reader, which reads forward -
     * the same message a mouse sends when its owner wants the next screen. */
    YAMD_CHECK(post_wheel(cui_app_native_window(win), -120));
    ran = yamd_fixture_window_step(win, 1, build_real_wheel_frame, &u);
    YAMD_CHECK_INT(ran, 1);
    after = u.app.shell.editor.scroll_y;
    YAMD_CHECK_NEAR(after, 3.0 * step, 0.5);
    if (after <= 0.0f) {
        yamd_test_note("real window (source): canvas %.0fx%.0f, one notch moved %.2f points",
                       u.app.shell.canvas_w, u.app.shell.canvas_h, after);
    }

    /* The view can hold a picture in the window's context: free it first. */
    yamd_app_free(&u.app);
    yamd_ui_destroy(u.ui);
    cui_app_destroy(win);
}

/* TC-SHELL-013: the window's accelerators. The hard part is not the key test,
 * it is that the canvas must *not* take the key: the capture runs in front of
 * CUI's own input handling, so a key it takes is a key no shortcut can see. */
static void case_shortcuts(void) {
    /* FR-WYS-003 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char dir[512], path[600];
    FILE *f;
    yamd_shell_command cmd;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/keys.md", dir);
    f = fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (f) {
        fputs("# hello\n", f);
        fclose(f);
    }
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(app.shell.render, 1);

    /* Ctrl+/: the view switches, and the canvas never saw the key. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_SLASH, true, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SOURCE_MODE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(app.shell.render, 0);

    /* And back, with the same key, from the source view. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_SLASH, true, CUI_MOD_PRIMARY);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SOURCE_MODE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(app.shell.render, 1);

    /* A plain key with no modifier is the editor's: the filter must not hand
     * every key to CUI just because some keys are accelerators. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_SLASH, true, 0);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 1);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NONE);

    /* Ctrl+S writes the file. The command comes out of the frame the way main.c
     * applies it: the frame returns it, the app runs it. */
    YAMD_CHECK(yamd_editor_text(&app.doc, "x", 1));
    YAMD_CHECK(app.doc.modified != 0);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_S, true, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SAVE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(app.doc.modified, 0);

    /* Ctrl+Q is not an accelerator: the canvas keeps it, queues it once, and the
     * route hands it back to CUI (nothing binds it) - so the queue drains and the
     * document did not change. (Ctrl+B is a style command now, tested in
     * TC-WYS-031.) */
    {
        size_t before = app.doc.len;
        cui_input_key(yamd_ui_ctx(ui), CUI_KEY_Q, true, CUI_MOD_PRIMARY);
        YAMD_CHECK_INT(yamd_ui_pending_events(ui), 1);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
        YAMD_CHECK_INT((int)app.doc.len, (int)before);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-SHELL-014: a click in the document places the caret. The click goes in
 * through the platform entry points, so CUI is the one that decides it happened
 * - the shell only reads the position CUI reports. */
static void case_click_caret(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char text[1024];
    size_t used;
    size_t want, here;
    double x = 0.0, y = 0.0, h = 0.0;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    /* Tall enough to scroll: the click's scroll arithmetic is half of what this
     * case is about, and a document shorter than the canvas has none. */
    used = (size_t)snprintf(text, sizeof text, "hello world\n\nsecond paragraph here\n\n");
    while (used < sizeof text - 32) {
        int n = snprintf(text + used, sizeof text - used, "filler line %u\n\n",
                         (unsigned)(used % 1000));
        if (n <= 0) break;
        used += (size_t)n;
    }
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, used), 1);
    app.doc.caret = app.doc.anchor = 0;
    for (i = 0; i < 3; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(app.shell.render, 1);
    YAMD_CHECK(app.shell.canvas_w > 100.0f);

    /* Click on the caret position of offset 6 and get offset 6 back: the two
     * directions are inverses, so this is a round trip, not a magic number. */
    want = 6;
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, want, &x, &y, &h), 0);
    {
        float wx = app.shell.canvas_x + (float)x;
        float wy = app.shell.canvas_y + (float)(y - yamd_doc_view_scroll_y(&app.shell.view) + h * 0.5);
        cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    if (app.doc.caret != want)
        yamd_test_note("click at %.1f,%.1f (canvas %.0f,%.0f) gave offset %u, wanted %u", x, y,
                       app.shell.canvas_x, app.shell.canvas_y, (unsigned)app.doc.caret,
                       (unsigned)want);
    YAMD_CHECK_INT((int)app.doc.caret, (int)want);

    /* The second paragraph: a click there must not land in the first one. */
    want = strlen("hello world\n\n") + 3;
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, want, &x, &y, &h), 0);
    {
        float wx = app.shell.canvas_x + (float)x;
        float wy = app.shell.canvas_y + (float)(y - yamd_doc_view_scroll_y(&app.shell.view) + h * 0.5);
        cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT((int)app.doc.caret, (int)want);

    /* Left of the text: the first byte of that paragraph. */
    {
        float wx = app.shell.canvas_x + 2.0f;
        float wy = app.shell.canvas_y + (float)(y - yamd_doc_view_scroll_y(&app.shell.view) + h * 0.5);
        cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    here = (size_t)(strlen("hello world\n\n"));
    YAMD_CHECK_INT((int)app.doc.caret, (int)here);

    /* Scrolled: the click is reported in canvas points, the caret lives in
     * document points, so the offset has to be added back exactly once. A click
     * that forgot the scroll would land a screenful of text away. */
    {
        size_t want2 = 0, probe;
        double x2 = 0.0, y2 = 0.0, h2 = 0.0;
        double scroll;
        yamd_ui_push_scroll(ui, 400.0f, 300.0f, 0.0f, -1.0f);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        YAMD_CHECK(yamd_doc_view_scroll_y(&app.shell.view) > 0.0);
        scroll = yamd_doc_view_scroll_y(&app.shell.view);
        /* Any offset comfortably inside the viewport will do, as long as it has
         * a point of its own: at a wrap and around a blank line two bytes are
         * drawn at one place, and a click there may name either of them
         * (TC-WYS-024 says why). The case does not have to know which line is
         * where - only that the answer is exact. */
        for (probe = here; probe + 1 < app.doc.len; probe++) {
            double px = 0.0, py = 0.0, ph = 0.0, qx = 0.0, qy = 0.0, qh = 0.0;
            double rx = 0.0, ry = 0.0, rh = 0.0;
            if (yamd_doc_view_caret(&app.shell.view, probe, &px, &py, &ph) != 0) continue;
            if (py - scroll <= 20.0 || py - scroll + ph >= (double)app.shell.canvas_h - 20.0)
                continue;
            if (yamd_doc_view_caret(&app.shell.view, probe + 1, &qx, &qy, &qh) == 0 &&
                qx == px && qy == py)
                continue;
            if (probe > 0 && yamd_doc_view_caret(&app.shell.view, probe - 1, &rx, &ry, &rh) == 0 &&
                rx == px && ry == py)
                continue;
            want2 = probe;
            break;
        }
        YAMD_CHECK(want2 != 0);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, want2, &x2, &y2, &h2), 0);
        {
            float wx = app.shell.canvas_x + (float)x2;
            float wy = app.shell.canvas_y + (float)(y2 - yamd_doc_view_scroll_y(&app.shell.view) +
                                                    h2 * 0.5);
            cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
            cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
            cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
        }
        if (app.doc.caret != want2)
            yamd_test_note("scrolled click: wanted %u of %u, got %u", (unsigned)want2,
                           (unsigned)app.doc.len, (unsigned)app.doc.caret);
        YAMD_CHECK_INT((int)app.doc.caret, (int)want2);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-SHELL-015: the source view's caret - up and down along the file's lines,
 * and the click that puts it there. The column the reader was in is kept while
 * moving, which is the part a naive "same byte column" gets wrong. */
static void case_source_line_keys(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char text[2048];
    size_t used = 0;
    int block;
    size_t l1, l2, l3, l4, l5;
    float step, pad, adv2;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    /* Forty blocks of "aaaa / bb / ccccc / dd": tall enough to scroll, and the
     * short lines are what the goal column has to survive. */
    for (block = 0; block < 40; block++) {
        int n = snprintf(text + used, sizeof text - used, "aaaa\nbb\nccccc\ndd\n");
        if (n <= 0) break;
        used += (size_t)n;
    }
    yamd_app_init(&app);
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, used), 1);
    l1 = yamd_doc_line_start(&app.doc, 1);
    l2 = yamd_doc_line_start(&app.doc, 2);
    l3 = yamd_doc_line_start(&app.doc, 3);
    l4 = yamd_doc_line_start(&app.doc, 4);
    l5 = yamd_doc_line_start(&app.doc, 5);
    YAMD_CHECK(l2 == l1 + 5 && l3 == l2 + 3 && l4 == l3 + 6 && l5 == l4 + 3);
    app.doc.caret = app.doc.anchor = l1 + 2; /* "aaaa", after the second a */
    {
        int i;
        for (i = 0; i < 2; i++) {
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
        }
    }
    YAMD_CHECK_INT(app.shell.editor.caret_line, 0);

    /* Down onto a shorter line: clamped to its end. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l2 + 2));
    YAMD_CHECK_INT(app.shell.editor.caret_line, 1);

    /* Down again: the *goal* column (3), not the clamped one (2). */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l3 + 2));

    /* Down to the last short line and back up: the column comes back each time. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l4 + 2));
    {
        int i;
        for (i = 0; i < 3; i++) {
            cui_input_key(yamd_ui_ctx(ui), CUI_KEY_UP, true, 0);
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
        }
    }
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l1 + 2));

    /* Up on the first line: nothing to move to, and the caret does not wander. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_UP, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l1 + 2));

    /* A horizontal key resets the goal: column 4 is what the next vertical move
     * must keep, and a stale goal of 3 would stop one character early. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_RIGHT, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l1 + 3));
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l2 + 2)); /* "bb" has no column 4 */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l3 + 3));

    /* And the click, in the source view: the position is the painted one -
     * measured with the same call the paint uses, not guessed. */
    step = app.shell.editor.font_size * app.shell.editor.line_height;
    pad = app.shell.editor.padding;
    adv2 = cui_measure_text(yamd_ui_ctx(ui), CUI_FONT_BODY, app.shell.editor.font_size, "cc", 2).width;
    {
        float wx = app.shell.canvas_x + pad + adv2 + 1.0f;
        float wy = app.shell.canvas_y + pad + 2.0f * step + step * 0.5f;
        cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        if (app.doc.caret != l3 + 2)
            yamd_test_note("source click: canvas %.0f,%.0f pad %.0f step %.1f adv %.1f; got %u want %u",
                           app.shell.canvas_x, app.shell.canvas_y, pad, step, adv2,
                           (unsigned)app.doc.caret, (unsigned)(l3 + 2));
        YAMD_CHECK_INT((int)app.doc.caret, (int)(l3 + 2));
    }

    /* Past the end of a line: the line's end, not the newline after it. */
    {
        float wx = app.shell.canvas_x + pad + 400.0f;
        float wy = app.shell.canvas_y + pad + 1.0f * step + step * 0.5f;
        cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        YAMD_CHECK_INT((int)app.doc.caret, (int)(l2 + 2));
    }

    /* Scrolled: the same row is a different line now, and the click has to add
     * the offset back. One notch is three lines, so screen row 1 is document
     * line 5. */
    {
        float wx = app.shell.canvas_x + pad + adv2 + 1.0f;
        float wy = app.shell.canvas_y + pad + 1.0f * step + step * 0.5f;
        yamd_ui_push_scroll(ui, 400.0f, 300.0f, 0.0f, -1.0f);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        YAMD_CHECK(app.shell.editor.scroll_y > 0.0f);
        cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        if (app.doc.caret != l5 + 2)
            yamd_test_note("scrolled click: got %u want %u (scroll %.1f)", (unsigned)app.doc.caret,
                           (unsigned)(l5 + 2), (double)app.shell.editor.scroll_y);
        YAMD_CHECK_INT((int)app.doc.caret, (int)(l5 + 2));
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-SHELL-016: up and down through the window's own route, in the view the
 * window opens on. The view's arithmetic is TC-WYS-025; what this case adds is
 * that the route sends the key to the right half - a caret that moves but a view
 * that does not follow is still useless. */
static void case_render_line_keys(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *text = "first paragraph\n\nsecond paragraph here\n\nthird\n";
    size_t first = 0, second, third;
    double x0 = 0.0, y0 = 0.0, h0 = 0.0, x1 = 0.0, y1 = 0.0, h1 = 0.0;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(app.shell.render, 1);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, strlen(text)), 1);
    second = (size_t)(strstr(text, "second") - text);
    third = (size_t)(strstr(text, "third") - text);
    YAMD_CHECK(first == 0 && second < third && third < app.doc.len);
    app.doc.caret = app.doc.anchor = first;
    for (i = 0; i < 3; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x0, &y0, &h0), 0);

    /* Down from the first paragraph's only line: the next block. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)second);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x1, &y1, &h1), 0);
    YAMD_CHECK(y1 > y0 + h0 * 0.5);
    YAMD_CHECK_NEAR(x1, x0, 0.01);

    /* Down again, then up twice: back where it started. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)third);
    for (i = 0; i < 2; i++) {
        cui_input_key(yamd_ui_ctx(ui), CUI_KEY_UP, true, 0);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT((int)app.doc.caret, (int)first);

    /* A paragraph that is only a picture has no run to land on. The step must
     * still arrive - at the block's own first byte - or a reader walking down
     * gets stuck above every image. */
    {
        const char *t2 = "one\n\n![](x.png)\n\ntwo\n";
        size_t pic, two;
        yamd_doc_set_text(&app.doc, t2, strlen(t2));
        pic = (size_t)(strstr(t2, "!") - t2);
        two = (size_t)(strstr(t2, "two") - t2);
        app.doc.caret = app.doc.anchor = 0;
        for (i = 0; i < 2; i++) {
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
        }
        cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        YAMD_CHECK_INT((int)app.doc.caret, (int)pic);
        cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        YAMD_CHECK_INT((int)app.doc.caret, (int)two);
    }

    /* And the code path that types still owns the caret: a printable key is the
     * editor's, not the line walker's. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_A, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK(yamd_ui_pending_events(ui) == 0); /* it was captured and routed, not lost */

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-SHELL-017: editing a table in the view the window opens on. Three things
 * have to be true at once - the cells have text at all, the caret can stand in
 * one, and the keys step between the places a caret can be seen instead of
 * through the pipes. */
static void case_table_edit(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| - | - |\n| c | d |\n";
    size_t cell_c = 22;
    double x = 0.0, y = 0.0, h = 0.0;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(app.shell.render, 1);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 2;
    for (i = 0; i < 3; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }

    /* The cells have text: before the fix that made tables parse under
     * `defer_inlines`, every cell was empty and this returned "nowhere to sit". */
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 2, &x, &y, &h), 0);
    YAMD_CHECK(x > 24.0);
    YAMD_CHECK(h > 0.0);

    /* Right walks what the reader sees: "a", the space, then the next cell's
     * "b" - two presses, not four. */
    {
        const size_t want[] = { 3, 6, 7, 22 };
        for (i = 0; i < (int)(sizeof want / sizeof want[0]); i++) {
            cui_input_key(yamd_ui_ctx(ui), CUI_KEY_RIGHT, true, 0);
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
            if (app.doc.caret != want[i])
                yamd_test_note("right %d: caret %u, wanted %u", i, (unsigned)app.doc.caret,
                               (unsigned)want[i]);
            YAMD_CHECK_INT((int)app.doc.caret, (int)want[i]);
        }
    }

    /* Down keeps the cell, up comes back: the row is the line, the cell is the
     * column, and the two are independent. */
    app.doc.caret = app.doc.anchor = 2;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)cell_c);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_UP, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.caret, 2);

    /* And typing goes into the cell: the caret is a source byte, so the text
     * lands between the right two pipes. */
    app.doc.caret = app.doc.anchor = cell_c;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK(yamd_editor_text(&app.doc, "X", 1));
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "| Xc | d |") != NULL);
    YAMD_CHECK_INT((int)app.doc.caret, (int)cell_c + 1);
    /* The row grew by one byte and the layout followed: the caret is still in a
     * cell, not in a pipe. */
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    YAMD_CHECK(x > 24.0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* One frame of the app, the three lines every interaction case repeats. */
static void frame_once(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static void press_key(yamd_ui *ui, cui_key key, int mods) {
    cui_input_key(yamd_ui_ctx(ui), key, true, mods);
}

/* TC-SHELL-018: HOME and END are the ends of the caret's own line, Ctrl+Home and
 * Ctrl+End the ends of the document, and a page is one screenful less one line -
 * in the source view, whose lines are the file's. The line's break is not part
 * of "the end of the line": END on "ccccc\n" stops before the newline, or the
 * caret would sit on the next line after a key that promised it would not. */
static void case_source_home_page(void) {
    /* FR-FIND-006 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char text[4096];
    size_t used = 0;
    size_t l[45];
    int block, i, page_lines;
    float step, pad;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    for (block = 0; block < 40; block++)
        used += (size_t)snprintf(text + used, sizeof text - used, "aaaa\nbb\nccccc\ndd\n");
    yamd_app_init(&app);
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, used), 1);
    for (i = 1; i <= 40; i++) l[i] = yamd_doc_line_start(&app.doc, i);
    app.doc.caret = app.doc.anchor = l[3] + 2; /* "ccccc", column 3 */
    frame_once(&app, ui);
    frame_once(&app, ui);
    step = app.shell.editor.font_size * app.shell.editor.line_height;
    pad = app.shell.editor.padding;

    /* END: the end of this line, which is the start of the next one less its
     * break - not the end of the document. */
    press_key(ui, CUI_KEY_END, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l[3] + 5));
    /* Again: it is already there, and nothing moves. */
    press_key(ui, CUI_KEY_END, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l[3] + 5));
    /* HOME: the first byte of this line, and the same key twice is the same
     * place - a "first press to the text, second to the margin" rule is not what
     * this editor promises. */
    press_key(ui, CUI_KEY_HOME, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)l[3]);
    press_key(ui, CUI_KEY_HOME, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)l[3]);

    /* The short line: END stops after its two characters, not at the break. */
    press_key(ui, CUI_KEY_DOWN, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)l[4]);
    press_key(ui, CUI_KEY_END, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l[4] + 2));

    /* The document's ends need the modifier, and they mean the same thing in
     * both views. */
    press_key(ui, CUI_KEY_END, CUI_MOD_CTRL);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)app.doc.len);
    press_key(ui, CUI_KEY_HOME, CUI_MOD_CTRL);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 0);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 0.0f, 0.01);

    /* A page down is one screenful of lines less one, and the column survives
     * it: from line 6, column 3 to line 6 + n, column 3. */
    page_lines = (int)(app.shell.canvas_h / step) - 1;
    YAMD_CHECK_INT(page_lines, 19);
    app.doc.caret = app.doc.anchor = l[6] + 2;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_PAGE_DOWN, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l[6 + page_lines] + 2));
    YAMD_CHECK_INT(app.shell.editor.caret_line, 6 + page_lines - 1);
    press_key(ui, CUI_KEY_PAGE_UP, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l[6] + 2));

    /* Page up at the top: no line to give, and the view goes back to the top of
     * the document rather than one margin into it (TC-SHELL-019 is the same
     * sentence for the arrow keys). */
    app.doc.caret = app.doc.anchor = l[1] + 2;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_PAGE_UP, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l[1] + 2));
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 0.0f, 0.01);
    YAMD_CHECK_NEAR(app.shell.editor.caret_y, pad, 0.01);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-SHELL-019: walking up to the first line leaves the document at the top.
 *
 * The follow used to scroll just far enough for the caret to be "inside the
 * canvas", which parks the caret on the canvas' top edge: two points wide
 * against the clip is a dot, and the margin the first line has when the document
 * opens is gone. Reaching the first line must give the same picture as opening
 * the file - offset 0, caret one margin down - and pressing up again must not
 * take it away. */
static void case_top_of_document(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char text[8192];
    size_t used = 0;
    int block, i;
    float step, pad;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    for (block = 0; block < 200; block++)
        used += (size_t)snprintf(text + used, sizeof text - used, "row %03d\n", block);
    yamd_app_init(&app);
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, used), 1);
    app.doc.caret = app.doc.anchor = yamd_doc_line_start(&app.doc, 120);
    frame_once(&app, ui);
    frame_once(&app, ui);
    step = app.shell.editor.font_size * app.shell.editor.line_height;
    pad = app.shell.editor.padding;
    /* The view followed the caret down to line 120 on the first frames. */
    YAMD_CHECK(app.shell.editor.scroll_y > 2000.0f);

    /* The wheel takes the view further away from the caret, which is what puts
     * it in the state the follow then has to answer for. */
    {
        float before = app.shell.editor.scroll_y;
        /* The wheel goes to the region the pointer is over: over the canvas. */
        cui_input_mouse_move(yamd_ui_ctx(ui), app.shell.canvas_x + app.shell.canvas_w * 0.5f,
                             app.shell.canvas_y + app.shell.canvas_h * 0.5f);
        frame_once(&app, ui);
        cui_input_scroll(yamd_ui_ctx(ui), 0.0f, -100.0f);
        frame_once(&app, ui);
        YAMD_CHECK(app.shell.editor.scroll_y > before);
    }

    /* Up to the first line, and then twice more. */
    for (i = 0; i < 130; i++) {
        press_key(ui, CUI_KEY_UP, 0);
        frame_once(&app, ui);
    }
    YAMD_CHECK_INT((int)app.doc.caret, 0);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 0.0f, 0.01);
    YAMD_CHECK_NEAR(app.shell.editor.caret_y, pad, 0.01);
    YAMD_CHECK(app.shell.editor.caret_y + step <= app.shell.canvas_h + 0.5f);

    press_key(ui, CUI_KEY_UP, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 0);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 0.0f, 0.01);
    YAMD_CHECK_NEAR(app.shell.editor.caret_y, pad, 0.01);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-SHELL-020: the wheel takes the view away from the caret. While the caret's
 * line is out of view the caret is not painted at all - the canvas used to clip
 * the bar to a two-point sliver at the top edge, the "dot" the reader saw - and
 * the next navigation key brings it back even when it has nowhere to move:
 * Up on the first line is still a request to see the caret, and Down on the
 * last line the same. */
static void case_caret_scrolled_away(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char text[8192];
    size_t used = 0;
    int block, n;
    const yamd_ui_rect_run *bars;
    float step, pad, cx, cy;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    for (block = 0; block < 200; block++)
        used += (size_t)snprintf(text + used, sizeof text - used, "row %03d\n", block);
    yamd_app_init(&app);
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, used), 1);
    app.doc.caret = app.doc.anchor = 0;
    frame_once(&app, ui);
    frame_once(&app, ui);
    step = app.shell.editor.font_size * app.shell.editor.line_height;
    pad = app.shell.editor.padding;
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 0.0f, 0.01);
    YAMD_CHECK_NEAR(app.shell.editor.caret_y, pad, 0.01);
    /* At rest the frame draws one bar: the caret, at the margin. */
    bars = yamd_ui_rect_runs(ui, &n);
    YAMD_CHECK_INT(n, 1);
    YAMD_CHECK_NEAR(bars[0].x, app.shell.canvas_x + pad, 0.01);

    /* 40 points into the document: the first line's top is 8 points above the
     * canvas and the caret is cut by the edge. The frame draws no bar at all -
     * a half-visible caret is not drawn. */
    cx = app.shell.canvas_x + app.shell.canvas_w * 0.5f;
    cy = app.shell.canvas_y + app.shell.canvas_h * 0.5f;
    cui_input_mouse_move(yamd_ui_ctx(ui), cx, cy);
    frame_once(&app, ui);
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, -(40.0f / (3.0f * step)));
    frame_once(&app, ui);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 40.0f, 0.01);
    YAMD_CHECK_INT((int)app.doc.caret, 0);
    YAMD_CHECK_NEAR(app.shell.editor.caret_y, pad - 40.0f, 0.01);
    YAMD_CHECK(app.shell.editor.caret_y < 0.0f);
    frame_once(&app, ui);
    bars = yamd_ui_rect_runs(ui, &n);
    YAMD_CHECK_INT(n, 0);

    /* Up on the first line has nowhere to go, and comes back to the caret all
     * the same: the document is at the top and the caret is a full bar again. */
    press_key(ui, CUI_KEY_UP, 0);
    frame_once(&app, ui);
    YAMD_CHECK_NEAR(app.shell.editor.scroll_y, 0.0f, 0.01);
    YAMD_CHECK_NEAR(app.shell.editor.caret_y, pad, 0.01);
    frame_once(&app, ui);
    bars = yamd_ui_rect_runs(ui, &n);
    YAMD_CHECK_INT(n, 1);
    YAMD_CHECK_NEAR(bars[0].y, app.shell.canvas_y + pad, 0.01);
    YAMD_CHECK_NEAR(bars[0].h, app.shell.editor.caret_h, 0.01);

    /* The same promise at the other end: the caret below the canvas, then Down
     * on the last line brings it back. */
    app.doc.caret = app.doc.anchor = app.doc.len;
    frame_once(&app, ui);
    frame_once(&app, ui);
    YAMD_CHECK(app.shell.editor.caret_y + step <= app.shell.canvas_h + 0.5f);
    yamd_editor_scroll_by(&app.shell.editor, -300.0);
    frame_once(&app, ui);
    YAMD_CHECK(app.shell.editor.caret_y > app.shell.canvas_h);
    frame_once(&app, ui);
    bars = yamd_ui_rect_runs(ui, &n);
    YAMD_CHECK_INT(n, 0);
    press_key(ui, CUI_KEY_DOWN, 0);
    frame_once(&app, ui);
    frame_once(&app, ui);
    YAMD_CHECK(app.shell.editor.caret_y >= 0.0f);
    YAMD_CHECK(app.shell.editor.caret_y + step <= app.shell.canvas_h + 0.5f);
    bars = yamd_ui_rect_runs(ui, &n);
    YAMD_CHECK_INT(n, 1);
    YAMD_CHECK_NEAR(bars[0].y, app.shell.canvas_y + app.shell.editor.caret_y, 0.01);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-SHELL-021: the selection from the keyboard, in the source view. Shift
 * with any movement extends it (the anchor stays, the caret moves); a plain
 * movement or a click drops it; typing, Backspace and Delete replace it. The
 * highlight is drawn per line under the ink, and an empty line inside the
 * selection still shows a space's width. HOME's two steps on an indented line
 * are here too: first the text, then the margin. */
static void case_selection_keys(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *text = "    indented line\nsecond line\nthird\nab\n\ncd\n";
    size_t len = strlen(text), l1, l2, l3, a, b;
    const yamd_ui_rect_run *bars;
    int count = 0;
    float pad, step, space_w, indent_w, word_w;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, len), 1);
    l1 = yamd_doc_line_start(&app.doc, 1);
    l2 = yamd_doc_line_start(&app.doc, 2);
    l3 = yamd_doc_line_start(&app.doc, 3);
    pad = app.shell.editor.padding;
    step = app.shell.editor.font_size * app.shell.editor.line_height;

    /* Shift+Right twice: anchor stays, the caret walks. */
    app.doc.caret = app.doc.anchor = l2 + 3;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_RIGHT, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_RIGHT, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l2 + 5));
    YAMD_CHECK_INT((int)app.doc.anchor, (int)(l2 + 3));
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, (int)(l2 + 3));
    YAMD_CHECK_INT((int)b, (int)(l2 + 5));

    /* Shift+Down carries the selection onto the next line, same column. */
    press_key(ui, CUI_KEY_DOWN, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.anchor, (int)(l2 + 3));
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l3 + 5)); /* "third" ends at 5 */

    /* A plain move drops it: the caret goes to the selection's edge. */
    press_key(ui, CUI_KEY_RIGHT, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l3 + 5));

    /* The selection rectangles, drawn before the ink: one per covered line,
     * measured with the same call the caret is placed with. */
    frame_once(&app, ui);
    space_w = cui_measure_text(yamd_ui_ctx(ui), CUI_FONT_BODY, app.shell.editor.font_size, " ", 1).width;
    indent_w = cui_measure_text(yamd_ui_ctx(ui), CUI_FONT_BODY, app.shell.editor.font_size, "    ", 4).width;
    word_w = cui_measure_text(yamd_ui_ctx(ui), CUI_FONT_BODY, app.shell.editor.font_size,
                              "indented line", 13).width;
    app.doc.anchor = l1 + 4;
    app.doc.caret = l1 + 17;
    frame_once(&app, ui);
    bars = yamd_ui_rect_runs(ui, &count);
    YAMD_CHECK_INT(count, 2); /* the selection bar and the caret */
    YAMD_CHECK_NEAR(bars[0].x, app.shell.canvas_x + pad + indent_w, 0.5);
    YAMD_CHECK_NEAR(bars[0].w, word_w, 0.5);
    YAMD_CHECK_NEAR(bars[0].h, step, 0.01);
    YAMD_CHECK_NEAR(bars[1].w, 2.0, 0.01);
    YAMD_CHECK_NEAR(bars[1].x, app.shell.canvas_x + pad + indent_w + word_w, 0.5);

    /* HOME on the indented line: first the text, then the margin - and Shift
     * turns the same two steps into an extension. */
    app.doc.caret = app.doc.anchor = l1 + 17;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_HOME, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l1 + 4));
    press_key(ui, CUI_KEY_HOME, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)l1);
    /* And from the margin it goes back to the text: the two places toggle. */
    press_key(ui, CUI_KEY_HOME, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l1 + 4));
    app.doc.caret = app.doc.anchor = l1 + 17;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_HOME, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)(l1 + 4));
    YAMD_CHECK_INT((int)app.doc.anchor, (int)(l1 + 17));
    press_key(ui, CUI_KEY_HOME, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, (int)l1);
    YAMD_CHECK_INT((int)app.doc.anchor, (int)(l1 + 17));

    /* A selection that crosses the empty line: that line still gets a space's
     * width, so the reader sees the break they are about to delete. */
    app.doc.anchor = 0;
    app.doc.caret = app.doc.len;
    frame_once(&app, ui);
    bars = yamd_ui_rect_runs(ui, &count);
    YAMD_CHECK(count >= 5);
    {
        int i, space_bars = 0;
        for (i = 0; i < count; i++)
            if (bars[i].w > space_w - 0.5f && bars[i].w < space_w + 0.5f) space_bars++;
        YAMD_CHECK(space_bars >= 1);
    }

    /* Ctrl+A selects everything; typing replaces it. */
    app.doc.caret = app.doc.anchor = l2;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_A, CUI_MOD_CTRL);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, (int)len);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    yamd_ui_push_text(ui, "X");
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "X");
    YAMD_CHECK_INT((int)app.doc.caret, 1);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);

    /* Backspace and Delete remove the selection, not a character beside it. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "hello world", 11), 1);
    app.doc.anchor = 6;
    app.doc.caret = 11;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_BACKSPACE, 0);
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "hello ");
    YAMD_CHECK_INT((int)app.doc.caret, 6);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "hello world", 11), 1);
    app.doc.anchor = 0;
    app.doc.caret = 6;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_DELETE, 0);
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "world");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Where a byte is on the screen of the source view, for the mouse cases: the
 * same `cui_measure_text` the paint uses, plus the canvas's own origin. */
static void source_byte_point(yamd_app *app, yamd_ui *ui, size_t offset, float *x, float *y) {
    int line = 1, col = 1;
    size_t start;
    const char *text = yamd_doc_text(&app->doc);
    float step = app->shell.editor.font_size * app->shell.editor.line_height;
    yamd_doc_line_col(&app->doc, offset, &line, &col);
    start = yamd_doc_line_start(&app->doc, line);
    *x = app->shell.canvas_x + app->shell.editor.padding +
         cui_measure_text(yamd_ui_ctx(ui), CUI_FONT_BODY, app->shell.editor.font_size,
                          text + start, (int)(offset - start)).width;
    *y = app->shell.canvas_y + app->shell.editor.padding + (float)(line - 1) * step + step * 0.5f;
}

/* TC-SHELL-022: the mouse. A press places both ends; dragging moves the caret
 * with the anchor left where the press put it; a second press on the same spot
 * within half a second selects the word; and a plain click drops the selection
 * again. */
static void case_selection_mouse(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *text = "alpha beta gamma\nsecond line\n";
    size_t len = strlen(text), a, b;
    float x0, y0, x1, y1;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, len), 1);
    app.doc.caret = app.doc.anchor = 0;
    frame_once(&app, ui);
    frame_once(&app, ui);

    /* Press inside "beta" (byte 8), drag into "gamma" (byte 14). */
    source_byte_point(&app, ui, 8, &x0, &y0);
    source_byte_point(&app, ui, 14, &x1, &y1);
    cui_input_mouse_move(yamd_ui_ctx(ui), x0, y0);
    frame_once(&app, ui);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
    frame_once(&app, ui);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 8);
    YAMD_CHECK_INT((int)app.doc.anchor, 8);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);
    cui_input_mouse_move(yamd_ui_ctx(ui), x1, y1);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 8);
    YAMD_CHECK_INT((int)b, 14);
    YAMD_CHECK_INT((int)app.doc.anchor, 8);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.anchor, 8);
    YAMD_CHECK_INT((int)app.doc.caret, 14);

    /* A plain click elsewhere drops the selection. */
    source_byte_point(&app, ui, 0, &x0, &y0);
    cui_input_mouse_move(yamd_ui_ctx(ui), x0, y0);
    frame_once(&app, ui);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);
    YAMD_CHECK_INT((int)app.doc.caret, 0);

    /* Two presses on the same point inside "beta": the word is selected, and
     * the carret ends at its right edge. */
    source_byte_point(&app, ui, 9, &x0, &y0);
    cui_input_mouse_move(yamd_ui_ctx(ui), x0, y0);
    frame_once(&app, ui);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
    frame_once(&app, ui);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    if (a != 6 || b != 10)
        yamd_test_note("double click at 9 selected %u..%u, wanted 6..10", (unsigned)a, (unsigned)b);
    YAMD_CHECK_INT((int)a, 6);
    YAMD_CHECK_INT((int)b, 10);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-SHELL-023: the table's keys, beyond typing inside a cell.
 *
 * Tab walks the cells in source order - header, body, the delimiter row has no
 * cells - and Shift+Tab walks back; from the last cell Tab appends an empty row
 * of the same width and puts the caret in its first cell. Outside a table Tab
 * in a paragraph inserts a tab in both views (docs/03 §3.6.2; the rendered
 * view's own rule table does it for paragraphs). And a cell taller than one display line
 * keeps the caret inside it while Down walks its own lines. */
static void case_table_tab(void) {
    /* FR-TBL-002 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| - | - |\n| c | d |\n";
    size_t len = strlen(table);
    char wide[1024];
    size_t wlen = 0, long_start, long_end, z_start;
    double x = 0.0, y = 0.0, h = 0.0, prev_y;
    int i, k;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, len), 1);
    app.doc.caret = app.doc.anchor = 2; /* "a" */
    frame_once(&app, ui);
    frame_once(&app, ui);

    /* Tab: a -> b -> c -> d. */
    press_key(ui, CUI_KEY_TAB, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 6);
    /* The walk collapses the selection: no anchor is left at the old caret
     * (otherwise the next keystroke replaces the skipped bytes). */
    YAMD_CHECK_INT((int)app.doc.anchor, 6);
    press_key(ui, CUI_KEY_TAB, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 22); /* past the delimiter row */
    press_key(ui, CUI_KEY_TAB, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 26);
    /* Shift+Tab walks back, to the end of the previous cell's text, and stops
     * at the first cell. */
    press_key(ui, CUI_KEY_TAB, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 23); /* after "c" */
    press_key(ui, CUI_KEY_TAB, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 7); /* after "b" */
    press_key(ui, CUI_KEY_TAB, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 3); /* after "a" */
    press_key(ui, CUI_KEY_TAB, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 3);

    /* Tab in the last cell: a new row of the table's width, caret in cell one. */
    app.doc.caret = app.doc.anchor = 26;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_TAB, 0);
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| c | d |\n|  |  |\n");
    YAMD_CHECK_INT((int)app.doc.len, 38);
    YAMD_CHECK_INT((int)app.doc.caret, 32);
    /* And Tab moves on through the new row, whose cells are empty. */
    press_key(ui, CUI_KEY_TAB, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 35);
    press_key(ui, CUI_KEY_TAB, CUI_MOD_SHIFT);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 33); /* the empty cell's spaces end at the pipe */

    /* Outside a table, in a paragraph: a Tab is a tab in both views
     * (docs/03 §3.6.2). */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "just a line", 11), 1);
    app.doc.caret = app.doc.anchor = 4;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_TAB, 0);
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "just\t a line");
    YAMD_CHECK_INT((int)app.doc.caret, 5);
    app.shell.render = 0;
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_TAB, 0);
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "just\t\t a line");
    YAMD_CHECK_INT((int)app.doc.caret, 6);
    app.shell.render = 1;

    /* A cell that wraps: Down walks the lines of the cell it is in. */
    wlen += (size_t)snprintf(wide + wlen, sizeof wide - wlen, "| a | b |\n| - | - |\n| ");
    long_start = wlen;
    for (k = 0; k < 160; k++) wide[wlen++] = 'w';
    long_end = wlen;
    wlen += (size_t)snprintf(wide + wlen, sizeof wide - wlen, " | d |\n");
    z_start = wlen + 2;
    wlen += (size_t)snprintf(wide + wlen, sizeof wide - wlen, "| z | y |\n");
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, wide, wlen), 1);
    app.doc.caret = app.doc.anchor = long_start;
    frame_once(&app, ui);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    prev_y = y;
    for (i = 0; i < 8; i++) {
        press_key(ui, CUI_KEY_DOWN, 0);
        frame_once(&app, ui);
        if (app.doc.caret < long_start || app.doc.caret > long_end) break;
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
        if (!(y > prev_y + 1.0))
            yamd_test_note("down %d: y %.1f -> %.1f, caret %u", i, prev_y, y,
                           (unsigned)app.doc.caret);
        YAMD_CHECK(y > prev_y + 1.0);
        prev_y = y;
    }
    /* It walked the cell's own lines (not one step) and only then left it,
     * into the first cell of the row below. */
    YAMD_CHECK(i >= 2);
    YAMD_CHECK_INT((int)app.doc.caret, (int)z_start);
    /* Up comes back the same way. */
    press_key(ui, CUI_KEY_UP, 0);
    frame_once(&app, ui);
    YAMD_CHECK(app.doc.caret >= long_start && app.doc.caret <= long_end);

    /* Typing right after a Tab walk inserts into the new cell instead of
     * replacing the bytes between the old caret and the new cell: that range
     * holds the cell's closing pipe, so a stale anchor turned "Tab, type"
     * into a corrupt table the parser no longer recognised. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, len), 1);
    app.doc.caret = app.doc.anchor = 3; /* after "a" */
    frame_once(&app, ui);
    frame_once(&app, ui);
    press_key(ui, CUI_KEY_TAB, 0);
    frame_once(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 6);
    YAMD_CHECK_INT((int)app.doc.anchor, 6);
    cui_input_text(yamd_ui_ctx(ui), "X");
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | Xb |\n| - | - |\n| c | d |\n");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Ctrl+<key> through the accelerator path: the key goes to CUI (the canvas
 * never sees it), the frame returns the command, and the caller runs it. */
static yamd_shell_command accel_cmd(yamd_app *app, yamd_ui *ui, cui_key key) {
    yamd_shell_command cmd;
    cui_input_key(yamd_ui_ctx(ui), key, true, CUI_MOD_PRIMARY);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

/* TC-SHELL-024: the clipboard. Copy puts the selected bytes on it and leaves
 * the selection and the document alone; Cut does the same and removes the
 * selection; Paste replaces the selection (or goes in at the caret). The three
 * keys are window accelerators, so they never reach the canvas. Newlines in the
 * clipboard take the document's own EOL (CRLF and a lone CR count as one
 * break); text that is not UTF-8 is refused with a message; an empty clipboard
 * pastes nothing. The menu greys Cut and Copy out when nothing is selected,
 * which the command's own no-op keeps consistent. */
static void case_clipboard(void) {
    /* FR-WYS-003 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *text = "alpha beta gamma\n";
    size_t a = 0, b = 0;
    yamd_shell_command cmd;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, strlen(text)), 1);
    frame_once(&app, ui);
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "");

    /* Copy: the selection goes to the clipboard, nothing else moves. */
    app.doc.anchor = 6;
    app.doc.caret = 10; /* "beta" */
    frame_once(&app, ui);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_C, true, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_COPY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "beta");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha beta gamma\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 6);
    YAMD_CHECK_INT((int)b, 10);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_INT((int)app.doc.caret, 10);

    /* FR-WYS-016: Copy with no selection acts on the whole current line. */
    app.doc.caret = app.doc.anchor = 0;
    frame_once(&app, ui);
    cmd = accel_cmd(&app, ui, CUI_KEY_C);
    YAMD_CHECK_INT(cmd, YAMD_CMD_COPY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "alpha beta gamma\n");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha beta gamma\n");

    /* Cut: the clipboard takes the selection and the selection goes away; the
     * caret lands where it started, and the document is modified. */
    app.doc.anchor = 0;
    app.doc.caret = 5; /* "alpha" */
    frame_once(&app, ui);
    cmd = accel_cmd(&app, ui, CUI_KEY_X);
    YAMD_CHECK_INT(cmd, YAMD_CMD_CUT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "alpha");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), " beta gamma\n");
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);
    YAMD_CHECK_INT((int)app.doc.caret, 0);
    YAMD_CHECK(app.doc.modified != 0);

    /* Paste at the caret: the text comes back where the cut left it. */
    cmd = accel_cmd(&app, ui, CUI_KEY_V);
    YAMD_CHECK_INT(cmd, YAMD_CMD_PASTE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha beta gamma\n");
    YAMD_CHECK_INT((int)app.doc.caret, 5);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);

    /* Paste over a selection replaces it. */
    app.doc.anchor = 6;
    app.doc.caret = 10; /* "beta" */
    frame_once(&app, ui);
    cmd = accel_cmd(&app, ui, CUI_KEY_V);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha alpha gamma\n");
    YAMD_CHECK_INT((int)app.doc.caret, 11);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);

    /* Line breaks take the document's EOL. This one is LF, so a CRLF
     * clipboard becomes LF. */
    yamd_ui_clipboard_set(ui, "one\r\ntwo\r\n");
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "x", 1), 1);
    app.doc.caret = app.doc.anchor = 1;
    frame_once(&app, ui);
    cmd = accel_cmd(&app, ui, CUI_KEY_V);
    YAMD_CHECK_INT(cmd, YAMD_CMD_PASTE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "xone\ntwo\n");
    YAMD_CHECK_INT((int)app.doc.caret, 9);

    /* A CRLF document gets CRLF back, from an LF clipboard. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "a\r\nb\r\n", 6), 1);
    app.doc.eol = YAMD_EOL_CRLF;
    app.doc.caret = app.doc.anchor = 6;
    frame_once(&app, ui);
    yamd_ui_clipboard_set(ui, "p\nq\n");
    cmd = accel_cmd(&app, ui, CUI_KEY_V);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a\r\nb\r\np\r\nq\r\n");
    YAMD_CHECK_INT((int)app.doc.caret, 12);

    /* Not UTF-8: refused, with a message, and the document untouched. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "ok", 2), 1);
    app.doc.eol = YAMD_EOL_LF;
    app.doc.caret = app.doc.anchor = 2;
    frame_once(&app, ui);
    yamd_ui_clipboard_set(ui, "\xff\xfe");
    cmd = accel_cmd(&app, ui, CUI_KEY_V);
    YAMD_CHECK_INT(cmd, YAMD_CMD_PASTE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "ok");
    YAMD_CHECK(strstr(app.message, "UTF-8") != NULL);

    /* An empty clipboard pastes nothing, and says nothing. */
    yamd_ui_clipboard_set(ui, "");
    cmd = accel_cmd(&app, ui, CUI_KEY_V);
    YAMD_CHECK_INT(cmd, YAMD_CMD_PASTE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "ok");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT(app.doc.modified, 0);

    /* The source view is the same document and the same clipboard. */
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "hello world", 11), 1);
    app.doc.anchor = 0;
    app.doc.caret = 5;
    frame_once(&app, ui);
    cmd = accel_cmd(&app, ui, CUI_KEY_C);
    YAMD_CHECK_INT(cmd, YAMD_CMD_COPY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "hello");
    app.doc.anchor = 6;
    app.doc.caret = 11;
    frame_once(&app, ui);
    cmd = accel_cmd(&app, ui, CUI_KEY_X);
    YAMD_CHECK_INT(cmd, YAMD_CMD_CUT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "hello ");
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "world");
    cmd = accel_cmd(&app, ui, CUI_KEY_V);
    YAMD_CHECK_INT(cmd, YAMD_CMD_PASTE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "hello world");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

#if defined(_WIN32)
/* The OS clipboard, straight from Win32: what another application would read
 * and write. The test deliberately does not go through CUI's hooks here - that
 * is the code under test, and the point is that the two sides agree. */
static int os_clip_set(const wchar_t *text) {
    size_t n;
    HGLOBAL mem;
    int tries;
    for (tries = 0; tries < 10; tries++) {
        if (OpenClipboard(NULL)) break;
        Sleep(10);
    }
    if (tries == 10) return 0;
    EmptyClipboard();
    n = wcslen(text) + 1;
    mem = GlobalAlloc(GMEM_MOVEABLE, n * sizeof(WCHAR));
    if (mem) {
        WCHAR *dst = GlobalLock(mem);
        if (dst) {
            memcpy(dst, text, n * sizeof(WCHAR));
            GlobalUnlock(mem);
            if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
        } else {
            GlobalFree(mem);
        }
    }
    CloseClipboard();
    return 1;
}

static int os_clip_get(wchar_t *out, size_t cap) {
    int ok = 0, tries;
    HANDLE h;
    for (tries = 0; tries < 10; tries++) {
        if (OpenClipboard(NULL)) break;
        Sleep(10);
    }
    if (tries == 10) return 0;
    h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const WCHAR *src = GlobalLock(h);
        if (src) {
            wcsncpy(out, src, cap - 1);
            out[cap - 1] = 0;
            GlobalUnlock(h);
            ok = 1;
        }
    }
    CloseClipboard();
    return ok;
}
#endif

#if defined(_WIN32)
/* The frame callback of a real window, as main.c runs it: build the frame and
 * carry out the command it returned in the same frame. */
typedef struct clip_win_user {
    yamd_app app;
    yamd_ui *ui;
    int frames;
    /* A key to hand to CUI just before this frame builds. The window loop ends
     * the previous frame (which clears its per-frame key state) before the
     * next frame begins, so a key injected between two steps would be wiped;
     * this is the same "key state set when the frame builds" the headless
     * cases get from `cui_input_key` before `yamd_ui_begin`. */
    cui_key key;
} clip_win_user;

static void clip_key(clip_win_user *u, cui_key key) {
    cui_input_key(yamd_ui_ctx(u->ui), key, true, CUI_MOD_PRIMARY);
}

static void build_clip_frame(cui_ctx *ctx, void *user) {
    clip_win_user *u = (clip_win_user *)user;
    yamd_shell_command cmd;
    u->ui = u->ui ? u->ui : yamd_ui_create_for_ctx(ctx);
    if (!u->ui) return;
    if (u->key) {
        clip_key(u, u->key);
        u->key = CUI_KEY_NONE;
    }
    cmd = yamd_app_frame(&u->app, u->ui);
    if (cmd != YAMD_CMD_NONE) (void)yamd_app_command(&u->app, cmd);
    u->frames++;
}
#endif

/* TC-SHELL-025: the clipboard across applications. A hidden real window drives
 * the actual Win32 hooks (the only backend this machine builds): Ctrl+C puts
 * the selection on the OS clipboard, where `os_clip_get` reads it; another
 * application's CRLF text on the OS clipboard lands in the document through
 * Ctrl+V with the document's own EOL; and a later overwrite by "another app"
 * is seen, so Paste reads the OS clipboard and not a cache of our own. */
static void case_clipboard_cross_app(void) {
#if defined(_WIN32)
    cui_app *win;
    clip_win_user u;
    wchar_t before[1024];
    wchar_t got[1024];
    int had_before;
    int ran;
    const char *doc = "alpha beta\ngamma delta\n";

    if (!yamd_fixture_window_available()) {
        yamd_test_note("no window could be created on this machine");
        return;
    }
    had_before = os_clip_get(before, sizeof before / sizeof before[0]);
    win = yamd_fixture_window_open("YaMD clipboard window", 900, 620);
    YAMD_CHECK(win != NULL);
    if (!win) return;

    memset(&u, 0, sizeof u);
    yamd_app_init(&u.app);
    YAMD_CHECK_INT(yamd_doc_set_text(&u.app.doc, doc, strlen(doc)), 1);
    ran = yamd_fixture_window_step(win, 3, build_clip_frame, &u);
    YAMD_CHECK_INT(ran, 3);
    YAMD_CHECK(u.ui != NULL);
    if (!u.ui) {
        yamd_app_free(&u.app);
        cui_app_destroy(win);
        return;
    }

    /* Ctrl+C in the real window: the selection goes to the OS clipboard. */
    u.app.doc.anchor = 6;
    u.app.doc.caret = 10; /* "beta" */
    u.key = CUI_KEY_C;
    (void)yamd_fixture_window_step(win, 1, build_clip_frame, &u);
    got[0] = 0;
    YAMD_CHECK_INT(os_clip_get(got, sizeof got / sizeof got[0]), 1);
    YAMD_CHECK(wcscmp(got, L"beta") == 0);
    YAMD_CHECK_STR(yamd_doc_text(&u.app.doc), doc);

    /* A selection that crosses a line break: CF_UNICODETEXT uses CRLF, so
     * another application reads a line break it understands, not a bare LF. */
    u.app.doc.anchor = 0;
    u.app.doc.caret = 11; /* "alpha beta\n" */
    u.key = CUI_KEY_C;
    (void)yamd_fixture_window_step(win, 1, build_clip_frame, &u);
    got[0] = 0;
    YAMD_CHECK_INT(os_clip_get(got, sizeof got / sizeof got[0]), 1);
    if (wcscmp(got, L"alpha beta\r\n") != 0)
        yamd_test_note("OS clipboard after copying a line: %ls", got);
    YAMD_CHECK(wcscmp(got, L"alpha beta\r\n") == 0);

    /* Another application's clipboard, with CRLF line breaks: Ctrl+V brings it
     * in with the document's EOL (LF here). */
    YAMD_CHECK_INT(os_clip_set(L"one\r\ntwo\r\n"), 1);
    /* The CUI API itself gives LF: CF_UNICODETEXT's CRLF is converted at the
     * Win32 hook, so every caller of cui_get_clipboard_text sees one
     * convention, not whatever the OS clipboard happens to store. */
    YAMD_CHECK_STR(cui_get_clipboard_text(cui_app_ui(win)), "one\ntwo\n");
    YAMD_CHECK_INT(yamd_doc_set_text(&u.app.doc, "x", 1), 1);
    u.app.doc.caret = u.app.doc.anchor = 1;
    u.key = CUI_KEY_V;
    (void)yamd_fixture_window_step(win, 1, build_clip_frame, &u);
    YAMD_CHECK_STR(yamd_doc_text(&u.app.doc), "xone\ntwo\n");

    /* A CRLF document gets CRLF back from an LF clipboard (the Win32 hook hands
     * LF to the app; the app writes the document's EOL). */
    YAMD_CHECK_INT(yamd_doc_set_text(&u.app.doc, "a\r\nb\r\n", 6), 1);
    u.app.doc.eol = YAMD_EOL_CRLF;
    u.app.doc.caret = u.app.doc.anchor = 6;
    YAMD_CHECK_INT(os_clip_set(L"p\nq\n"), 1);
    u.key = CUI_KEY_V;
    (void)yamd_fixture_window_step(win, 1, build_clip_frame, &u);
    YAMD_CHECK_STR(yamd_doc_text(&u.app.doc), "a\r\nb\r\np\r\nq\r\n");

    /* Another application overwrites the OS clipboard after YaMD copied: Paste
     * must see the new text, so it is reading the OS clipboard and not an
     * in-process copy of what YaMD last put there. */
    YAMD_CHECK_INT(yamd_doc_set_text(&u.app.doc, "z", 1), 1);
    u.app.doc.eol = YAMD_EOL_LF;
    u.app.doc.caret = u.app.doc.anchor = 1;
    YAMD_CHECK_INT(os_clip_set(L"other"), 1);
    u.key = CUI_KEY_V;
    (void)yamd_fixture_window_step(win, 1, build_clip_frame, &u);
    YAMD_CHECK_STR(yamd_doc_text(&u.app.doc), "zother");

    /* Put the machine's clipboard back the way it was. */
    if (had_before) (void)os_clip_set(before);

    yamd_app_free(&u.app);
    yamd_ui_destroy(u.ui);
    cui_app_destroy(win);
#else
    yamd_test_note("the cross-application clipboard case runs on Windows");
#endif
}

/* The title bar row is built under its own pushed id and the menu bar under
 * another inside it, so a trigger's id depends on both. Read their rects back
 * with the same stack. */
static cui_rect titlebar_rect(cui_ctx *ctx) {
    return cui_get_rect(ctx, cui_make_id(ctx, "titlebar"));
}

static cui_rect titlebar_menu_rect(cui_ctx *ctx, const char *label) {
    cui_rect r;
    cui_push_id(ctx, "titlebar");
    cui_push_id(ctx, "menubar");
    r = cui_get_rect(ctx, cui_make_id(ctx, label));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static cui_rect titlebar_button_rect(cui_ctx *ctx, const char *id_str) {
    cui_rect r;
    cui_push_id(ctx, "titlebar");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    return r;
}

typedef struct titlebar_win_user {
    yamd_app app;
    yamd_ui *ui;
} titlebar_win_user;

#if defined(_WIN32)
static void build_titlebar_frame(cui_ctx *ctx, void *user) {
    titlebar_win_user *u = (titlebar_win_user *)user;
    u->ui = u->ui ? u->ui : yamd_ui_create_for_ctx(ctx);
    if (!u->ui) return;
    (void)yamd_app_frame(&u->app, u->ui);
}
#endif

#if defined(_WIN32)
/* What the platform asks when deciding whether a point drags the window, is
 * client content, or is the maximize button: the same WM_NCHITTEST the
 * window procedure answers. */
static int titlebar_hit(HWND hwnd, cui_ctx *ctx, float lx, float ly) {
    float scale = cui_dpi_scale(ctx);
    POINT p;
    if (!hwnd) return -1;
    p.x = (LONG)(lx * scale + 0.5f);
    p.y = (LONG)(ly * scale + 0.5f);
    if (!ClientToScreen(hwnd, &p)) return -1;
    return (int)SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM((short)p.x, (short)p.y));
}
#endif

/* TC-SHELL-026: the system title bar is gone. The shell draws its own 40pt
 * title bar row: the menu bar is inside that row on the left and, in a real
 * window, the window buttons follow it up to the right edge, with the document
 * tabs below. The platform hit test must keep the caption drag area (blank
 * bar, and the maximize button as system snap target) apart from the menu
 * triggers, which stay client hits so clicks open the menus. */
static void case_custom_title_bar(void) {
    yamd_ui *ui = yamd_ui_create(900, 600, 1.0f);
    yamd_app app;
    cui_ctx *ctx;
    cui_rect tb, file_r, help_r, tabs_r;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 0;
    for (i = 0; i < 3; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    ctx = yamd_ui_ctx(ui);
    tb = titlebar_rect(ctx);
    YAMD_CHECK(tb.w > 0.0f && tb.h > 0.0f);
    YAMD_CHECK_NEAR((double)tb.x, 0.0, 0.5);
    YAMD_CHECK_NEAR((double)tb.y, 0.0, 0.5);
    YAMD_CHECK_NEAR((double)tb.w, 900.0, 1.5);
    YAMD_CHECK_NEAR((double)tb.h, 40.0, 0.5);

    file_r = titlebar_menu_rect(ctx, "File");
    help_r = titlebar_menu_rect(ctx, "Help");
    YAMD_CHECK(file_r.w > 0.0f && file_r.h > 0.0f);
    YAMD_CHECK(help_r.w > 0.0f && help_r.h > 0.0f);
    YAMD_CHECK(file_r.x >= tb.x && file_r.y >= tb.y &&
               file_r.x + file_r.w <= tb.x + tb.w && file_r.y + file_r.h <= tb.y + tb.h);
    YAMD_CHECK(help_r.x > file_r.x && help_r.y >= tb.y &&
               help_r.y + help_r.h <= tb.y + tb.h);
    YAMD_CHECK(file_r.h < tb.h); /* triggers sit inside the bar, not fill it */

    /* Without a window frame hook there are no window buttons: the row is the
     * same bar without them where the system keeps its caption. */
    YAMD_CHECK_NEAR((double)titlebar_button_rect(ctx, "#close").w, 0.0, 0.01);

    /* The strip's outer scroll box: cui_doc_tabs derives its id from "tabs". */
    tabs_r = cui_get_rect(ctx, cui_make_id(ctx, "tabs") ^ 0xD0C7u);
    YAMD_CHECK(tabs_r.h > 0.0f);
    YAMD_CHECK(tabs_r.y >= tb.y + tb.h - 0.5f);
    YAMD_CHECK(app.shell.canvas_y >= tb.y + tb.h - 0.5f);
    YAMD_CHECK(app.shell.canvas_h > 0.0f);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);

#if defined(_WIN32)
    if (yamd_fixture_window_available()) {
        cui_app *win = yamd_fixture_window_open("YaMD title bar window", 900, 600);
        titlebar_win_user u;
        YAMD_CHECK(win != NULL);
        if (win) {
            YAMD_CHECK(cui_app_custom_title_bar(win));
            memset(&u, 0, sizeof u);
            yamd_app_init(&u.app);
            (void)yamd_fixture_window_step(win, 3, build_titlebar_frame, &u);
            YAMD_CHECK(u.ui != NULL);
            if (u.ui) {
                cui_ctx *wctx = yamd_ui_ctx(u.ui);
                cui_rect wtb = titlebar_rect(wctx);
                cui_rect wfile = titlebar_menu_rect(wctx, "File");
                cui_rect whelp = titlebar_menu_rect(wctx, "Help");
                cui_rect wmin = titlebar_button_rect(wctx, "#minimize");
                cui_rect wmax = titlebar_button_rect(wctx, "#maximize");
                cui_rect wclose = titlebar_button_rect(wctx, "#close");
                HWND hwnd = (HWND)cui_app_native_window(win);
                float blank_x;

                YAMD_CHECK(wtb.w > 0.0f && wtb.h > 0.0f);
                YAMD_CHECK(wfile.w > 0.0f && whelp.w > 0.0f);
                YAMD_CHECK(wmin.w > 0.0f && wmax.w > 0.0f && wclose.w > 0.0f);
                /* The three buttons are the last thing in the row, in order,
                 * with close flush to the right edge. */
                YAMD_CHECK(wmin.x >= whelp.x + whelp.w);
                YAMD_CHECK(wmin.x < wmax.x && wmax.x < wclose.x);
                YAMD_CHECK_NEAR((double)(wclose.x + wclose.w), (double)(wtb.x + wtb.w), 0.5);
                YAMD_CHECK(wmin.y >= wtb.y && wmin.y + wmin.h <= wtb.y + wtb.h + 0.5f);

                /* The window system's hit test: blank title bar space is the
                 * caption (drag, double-click maximize), the maximize button
                 * is its snap target, and a menu trigger is client content so
                 * the click reaches the menu. */
                blank_x = (whelp.x + whelp.w + wmin.x) * 0.5f;
                YAMD_CHECK_INT(titlebar_hit(hwnd, wctx, blank_x, wtb.y + wtb.h * 0.5f), HTCAPTION);
                YAMD_CHECK_INT(titlebar_hit(hwnd, wctx, wfile.x + wfile.w * 0.5f,
                                            wfile.y + wfile.h * 0.5f),
                               HTCLIENT);
                YAMD_CHECK_INT(titlebar_hit(hwnd, wctx, wmax.x + wmax.w * 0.5f,
                                            wmax.y + wmax.h * 0.5f),
                               HTMAXBUTTON);
            }
            yamd_app_free(&u.app);
            if (u.ui) yamd_ui_destroy(u.ui);
            cui_app_destroy(win);
        }
    }
#endif
}

/* TC-SHELL-027: Help > About YaMD opens a modal with the app's mark, its name
 * and purpose, the versions it is built from and the GitHub repository link.
 * The mark is an embedded SVG (from images/) rasterised once and cached; it
 * follows the surface theme, so switching to the dark theme rebuilds the
 * texture; the dialog is translated with the interface language; other dialogs
 * and commands stay closed while it is open; clicking the repository address
 * asks the system to open it; Close and Esc close it and the cached texture is
 * released with the shell. */
static cui_rect about_panel_rect(yamd_ui *ui, const char *title) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_id dlg = cui_make_id(ctx, title) ^ 0xD1A106u;
    return cui_get_rect(ctx, dlg ^ 0x9A4Eu);
}

static cui_rect about_control_rect(yamd_ui *ui, const char *title, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, title) ^ 0xD1A106u));
    cui_push_id(ctx, "about");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static void about_frames(yamd_app *app, yamd_ui *ui, int n) {
    int i;
    for (i = 0; i < n; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(app, ui);
        yamd_ui_end(ui);
    }
}

static void about_click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    about_frames(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    about_frames(app, ui, 1);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    about_frames(app, ui, 2);
}

static void about_click_control(yamd_app *app, yamd_ui *ui, const char *title,
                                const char *id_str) {
    cui_rect r = about_control_rect(ui, title, id_str);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        about_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

static unsigned int about_pixel(const unsigned char *rgba, int width, int x, int y) {
    const unsigned char *p = rgba + ((size_t)y * (size_t)width + (size_t)x) * 4u;
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) |
           ((unsigned int)p[3] << 24);
}

static int about_lum(unsigned int px) {
    return (int)(px & 255u) + (int)((px >> 8) & 255u) + (int)((px >> 16) & 255u);
}

/* Ink inside a rect: pixels that differ from the surface colour; of those,
 * how many read dark (ink for a light surface) or bright (ink for a dark
 * one). The mark is the only thing drawn in the logo box - no caption - so
 * the box isolates it. */
static void about_scan_ink(const unsigned char *fb, int fw, cui_rect r, unsigned int bg,
                           int *ink, int *dark, int *bright) {
    int x0 = (int)r.x + 3, x1 = (int)(r.x + r.w) - 3;
    int y0 = (int)r.y + 3, y1 = (int)(r.y + r.h) - 3;
    int x, y, br = (int)(bg & 255u), bgc = (int)((bg >> 8) & 255u);
    int bb = (int)((bg >> 16) & 255u);
    *ink = *dark = *bright = 0;
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            unsigned int px = about_pixel(fb, fw, x, y);
            int dr = (int)(px & 255u) - br, dg = (int)((px >> 8) & 255u) - bgc;
            int db = (int)((px >> 16) & 255u) - bb;
            int lum;
            if (abs(dr) + abs(dg) + abs(db) <= 30) continue;
            (*ink)++;
            lum = about_lum(px);
            if (lum < 200) (*dark)++;
            if (lum > 400) (*bright)++;
        }
    }
}

/* Pixels of the logo's two brand colours inside a rect: foliage green
 * (#6FA84F, G well above R and B) and trunk brown (#8B5E3C, R > G > B).
 * Antialiased blends with the surface fall outside both ranges, so the
 * counts only include the solid interior of each shape. */
static void about_scan_logo_colors(const unsigned char *fb, int fw, cui_rect r,
                                   int *green, int *brown) {
    int x0 = (int)r.x + 1, x1 = (int)(r.x + r.w) - 1;
    int y0 = (int)r.y + 1, y1 = (int)(r.y + r.h) - 1;
    int x, y;
    *green = *brown = 0;
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            unsigned int px = about_pixel(fb, fw, x, y);
            int red = (int)(px & 255u), grn = (int)((px >> 8) & 255u);
            int blu = (int)((px >> 16) & 255u);
            if (grn >= 120 && grn - red >= 30 && grn - blu >= 50) (*green)++;
            else if (red >= 100 && red - grn >= 25 && grn - blu >= 20) (*brown)++;
        }
    }
}

static void case_about_dialog(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    unsigned char *fb;
    cui_rect panel, logo, info, link_r, close_r;
    unsigned int bg, leaf, trunk;
    int bg_sum, ink, dark_px, bright_px, green_px, brown_px;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 0;
    fb = (unsigned char *)malloc(800u * 600u * 4u);
    YAMD_CHECK(fb != NULL);
    if (!fb) {
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        return;
    }
    about_frames(&app, ui, 3);

    /* Help > About YaMD is a modal now, not a status bar line. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_ABOUT), 1);
    YAMD_CHECK(app.shell.about_open);
    about_frames(&app, ui, 40);

    panel = about_panel_rect(ui, "About YaMD");
    logo = about_control_rect(ui, "About YaMD", "logo");
    info = about_control_rect(ui, "About YaMD", "info");
    close_r = about_control_rect(ui, "About YaMD", "Close");
    YAMD_CHECK_NEAR((double)panel.w, 440.0, 2.0);
    YAMD_CHECK(panel.h > 0.0f);
    YAMD_CHECK(panel.x >= 0.0f && panel.y >= 0.0f &&
               panel.x + panel.w <= 800.5f && panel.y + panel.h <= 600.5f);
    YAMD_CHECK_NEAR((double)logo.w, 72.0, 1.0);
    YAMD_CHECK_NEAR((double)logo.h, 72.0, 1.0);
    YAMD_CHECK(logo.x >= panel.x + 20.0f && logo.y >= panel.y + 20.0f &&
               logo.x + logo.w <= panel.x + panel.w - 20.0f &&
               logo.y + logo.h <= panel.y + panel.h - 20.0f);
    /* The name and purpose sit to the right of the mark, in the same row. */
    YAMD_CHECK(info.x >= logo.x + logo.w + 10.0f);
    YAMD_CHECK(info.x + info.w <= panel.x + panel.w - 20.0f);
    YAMD_CHECK(info.y < logo.y + logo.h && info.y + info.h > logo.y);
    /* The Close button is in the footer below both. */
    YAMD_CHECK(close_r.w > 0.0f && close_r.h > 0.0f);
    YAMD_CHECK(close_r.x >= panel.x && close_r.x + close_r.w <= panel.x + panel.w);
    YAMD_CHECK(close_r.y >= logo.y + logo.h);

    /* The GitHub repository address sits in the facts between the versions
     * and the footer, inside the panel; clicking it asks the system to open
     * the address and leaves the dialog open. */
    link_r = about_control_rect(ui, "About YaMD", "https://github.com/lichuhui/YaMD");
    YAMD_CHECK(link_r.w > 0.0f && link_r.h > 0.0f);
    YAMD_CHECK(link_r.x >= panel.x + 20.0f &&
               link_r.x + link_r.w <= panel.x + panel.w - 20.0f);
    YAMD_CHECK(link_r.y >= logo.y + logo.h);
    YAMD_CHECK(link_r.y + link_r.h <= close_r.y);
    YAMD_CHECK_STR(yamd_ui_opened_url(ui), "");
    about_click_control(&app, ui, "About YaMD", "https://github.com/lichuhui/YaMD");
    about_frames(&app, ui, 2);
    YAMD_CHECK_STR(yamd_ui_opened_url(ui), "https://github.com/lichuhui/YaMD");
    YAMD_CHECK(app.shell.about_open);

    /* While it is open, other dialogs and a second About do not open. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 0);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_OPEN), 0);
    YAMD_CHECK_FALSE(app.shell.open_picker_open);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_ABOUT), 0);

    /* Light surface: the logo's green leaves and brown trunk are drawn. */
    memset(fb, 0, 800u * 600u * 4u);
    yamd_ui_render(ui, fb, 800, 600);
    bg = about_pixel(fb, 800, (int)(panel.x + 10.0f), (int)(panel.y + panel.h * 0.5f));
    bg_sum = about_lum(bg);
    YAMD_CHECK(bg_sum > 600);
    about_scan_ink(fb, 800, logo, bg, &ink, &dark_px, &bright_px);
    YAMD_CHECK(ink > 200);
    about_scan_logo_colors(fb, 800, logo, &green_px, &brown_px);
    YAMD_CHECK(green_px > 100);
    YAMD_CHECK(brown_px > 100);
    /* A point inside the left leaf is foliage green, and one on the lower
     * right of the ring is trunk brown. */
    leaf = about_pixel(fb, 800, (int)logo.x + 11, (int)logo.y + 7);
    YAMD_CHECK((int)(leaf & 255u) < (int)((leaf >> 8) & 255u) &&
               (int)((leaf >> 8) & 255u) > (int)((leaf >> 16) & 255u) + 40);
    YAMD_CHECK_NEAR((double)about_lum(leaf), 358.0, 25.0);
    trunk = about_pixel(fb, 800, (int)logo.x + 49, (int)logo.y + 62);
    YAMD_CHECK((int)(trunk & 255u) > (int)((trunk >> 8) & 255u) &&
               (int)((trunk >> 8) & 255u) > (int)((trunk >> 16) & 255u));
    YAMD_CHECK_NEAR((double)about_lum(trunk), 293.0, 25.0);
    YAMD_CHECK_INT(app.shell.about_logo_dark, 0);
    YAMD_CHECK(app.shell.about_logo != YAMD_UI_IMAGE_NONE);

    /* Dark surface: the cached texture is rebuilt for the dark theme slot
     * (same self-coloured logo) and the dialog surface itself turns dark. */
    yamd_ui_set_dark(ui, 1);
    about_frames(&app, ui, 4);
    YAMD_CHECK_INT(app.shell.about_logo_dark, 1);
    panel = about_panel_rect(ui, "About YaMD");
    logo = about_control_rect(ui, "About YaMD", "logo");
    memset(fb, 0, 800u * 600u * 4u);
    yamd_ui_render(ui, fb, 800, 600);
    bg = about_pixel(fb, 800, (int)(panel.x + 10.0f), (int)(panel.y + panel.h * 0.5f));
    YAMD_CHECK(about_lum(bg) < 300);
    about_scan_ink(fb, 800, logo, bg, &ink, &dark_px, &bright_px);
    YAMD_CHECK(ink > 200);
    about_scan_logo_colors(fb, 800, logo, &green_px, &brown_px);
    YAMD_CHECK(green_px > 100);
    YAMD_CHECK(brown_px > 100);
    leaf = about_pixel(fb, 800, (int)logo.x + 11, (int)logo.y + 7);
    YAMD_CHECK_NEAR((double)about_lum(leaf), 358.0, 25.0);
    yamd_ui_set_dark(ui, 0);
    about_frames(&app, ui, 4);
    YAMD_CHECK_INT(app.shell.about_logo_dark, 0);

    /* Close button closes it. */
    about_click_control(&app, ui, "About YaMD", "Close");
    about_frames(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.about_open);

    /* Esc closes it too. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_ABOUT), 1);
    about_frames(&app, ui, 3);
    YAMD_CHECK(app.shell.about_open);
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        cui_input_key(ctx, CUI_KEY_ESCAPE, true, 0);
        cui_input_key(ctx, CUI_KEY_ESCAPE, false, 0);
    }
    about_frames(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.about_open);

    /* Chinese: the dialog title and its Close button are translated, and the
     * mark is still drawn. */
    yamd_i18n_init();
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    YAMD_CHECK_STR(yamd_i18n_tr("About YaMD"), "关于 YaMD");
    YAMD_CHECK_STR(yamd_i18n_tr("Open the YaMD repository in your browser"),
                   "在浏览器中打开 YaMD 的 GitHub 仓库");
    about_frames(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_ABOUT), 1);
    about_frames(&app, ui, 40);
    panel = about_panel_rect(ui, "关于 YaMD");
    logo = about_control_rect(ui, "关于 YaMD", "logo");
    close_r = about_control_rect(ui, "关于 YaMD", "关闭");
    YAMD_CHECK(panel.w > 430.0f && panel.h > 0.0f);
    YAMD_CHECK_NEAR((double)logo.w, 72.0, 1.0);
    YAMD_CHECK(close_r.w > 0.0f && close_r.h > 0.0f);
    YAMD_CHECK(about_control_rect(ui, "关于 YaMD", "Close").w == 0.0f);
    link_r = about_control_rect(ui, "关于 YaMD", "https://github.com/lichuhui/YaMD");
    YAMD_CHECK(link_r.w > 0.0f && link_r.h > 0.0f &&
               link_r.x + link_r.w <= panel.x + panel.w - 20.0f);
    memset(fb, 0, 800u * 600u * 4u);
    yamd_ui_render(ui, fb, 800, 600);
    bg = about_pixel(fb, 800, (int)(panel.x + 10.0f), (int)(panel.y + panel.h * 0.5f));
    about_scan_ink(fb, 800, logo, bg, &ink, &dark_px, &bright_px);
    YAMD_CHECK(ink > 200);
    about_click_control(&app, ui, "关于 YaMD", "关闭");
    about_frames(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.about_open);
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    about_frames(&app, ui, 2);
    yamd_i18n_shutdown();

    /* The cached mark is released with the shell while the context is alive. */
    YAMD_CHECK(app.shell.about_logo != YAMD_UI_IMAGE_NONE);
    yamd_app_free(&app);
    YAMD_CHECK(app.shell.about_logo == YAMD_UI_IMAGE_NONE);
    yamd_ui_destroy(ui);
    free(fb);
}


/* TC-SHELL-028: New file and switching tabs hand the keyboard back to the
 * canvas. Choosing File > New (through the keyboard menu path and through a
 * real pointer click, which clears focus on the non-focusable menu item), the
 * new tab's canvas is focused without a click, so typing lands in the new
 * document; switching tabs does the same. */
static cui_rect new_file_menu_item_rect(cui_ctx *ctx, const char *menu_label,
                                        const char *item_label) {
    cui_rect r;
    cui_id tid, pid;
    cui_push_id(ctx, "titlebar");
    cui_push_id(ctx, "menubar");
    tid = cui_make_id(ctx, menu_label);
    pid = tid ^ 0x3E40B4u;
    cui_push_id_int(ctx, (int)pid);
    r = cui_get_rect(ctx, cui_make_id(ctx, item_label));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static yamd_shell_command shell_click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command cmd;
    cui_input_mouse_move(ctx, x, y);
    frame_once(app, ui);
    frame_once(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    frame_once(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

static void case_new_file_focus(void) {
    yamd_ui *ui = yamd_ui_create(900, 650, 1.0f);
    yamd_app app;
    cui_ctx *ctx;
    yamd_shell_command cmd;
    cui_rect file_r, item_r;
    const char *item_label = "New";
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    for (i = 0; i < (int)yamd_cmd_table_count; i++)
        if (yamd_cmd_table[i].id == YAMD_CMD_NEW)
            item_label = yamd_i18n_tr(yamd_cmd_table[i].label);
    ctx = yamd_ui_ctx(ui);
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 0;
    for (i = 0; i < 3; i++) frame_once(&app, ui);
    YAMD_CHECK(cui_focused_id(ctx) == (cui_id)app.shell.canvas_id);

    /* F10 -> File menu -> first item (New) via the real keyboard menu path. */
    cui_input_key(ctx, CUI_KEY_F10, true, 0);
    cui_input_key(ctx, CUI_KEY_F10, false, 0);
    frame_once(&app, ui);
    YAMD_CHECK(cui_focused_id(ctx) != (cui_id)app.shell.canvas_id);
    cui_input_key(ctx, CUI_KEY_DOWN, true, 0);
    cui_input_key(ctx, CUI_KEY_DOWN, false, 0);
    frame_once(&app, ui);
    cui_input_key(ctx, CUI_KEY_ENTER, true, 0);
    cui_input_key(ctx, CUI_KEY_ENTER, false, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NEW);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    frame_once(&app, ui);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK(cui_focused_id(ctx) == (cui_id)app.shell.canvas_id);

    /* The new document is typable straight away. */
    cui_input_text(ctx, "fresh");
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "fresh");

    /* Switching back to the first tab also leaves the canvas ready to type. */
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    frame_once(&app, ui);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK(cui_focused_id(ctx) == (cui_id)app.shell.canvas_id);
    cui_input_text(ctx, "old");
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "old");

    /* File > New by mouse: clicking the non-focusable menu item drops keyboard
     * focus, so the new tab only types if the canvas asks for it back. */
    file_r = titlebar_menu_rect(ctx, yamd_i18n_tr("File"));
    YAMD_CHECK(file_r.w > 0.0f && file_r.h > 0.0f);
    (void)shell_click_at(&app, ui, file_r.x + file_r.w * 0.5f,
                         file_r.y + file_r.h * 0.5f);
    for (i = 0; i < 12; i++) frame_once(&app, ui);
    item_r = new_file_menu_item_rect(ctx, yamd_i18n_tr("File"), item_label);
    YAMD_CHECK(item_r.w > 0.0f && item_r.h > 0.0f);
    cmd = shell_click_at(&app, ui, item_r.x + item_r.w * 0.5f,
                         item_r.y + item_r.h * 0.5f);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NEW);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    frame_once(&app, ui);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 2);
    YAMD_CHECK(cui_focused_id(ctx) == (cui_id)app.shell.canvas_id);
    cui_input_text(ctx, "mouse");
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "mouse");

    /* Rendered view: a brand-new empty document has no block box to measure
     * against, yet the caret still has to exist on its first line and be drawn -
     * "focus is on the canvas" is not what the reader sees. */
    app.shell.render = 1;
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_NEW), 1);
    frame_once(&app, ui);
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 3);
    YAMD_CHECK(cui_focused_id(ctx) == (cui_id)app.shell.canvas_id);
    YAMD_CHECK(cui_component_has_input(ctx, (cui_id)app.shell.canvas_id));
    {
        double cx = 0.0, cy = 0.0, ch = 0.0;
        double scroll_;
        unsigned char *fb;
        int px, py;
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        YAMD_CHECK_NEAR(cx, yamd_doc_view_column_left(&app.shell.view), 0.01);
        YAMD_CHECK(ch > 0.0);
        YAMD_CHECK_INT(app.shell.caret_blink_on, 1);
        fb = (unsigned char *)calloc(900u * 650u * 4u, 1);
        YAMD_CHECK(fb != NULL);
        if (fb) {
            yamd_ui_render(ui, fb, 900, 650);
            scroll_ = yamd_doc_view_scroll_y(&app.shell.view);
            px = (int)((double)app.shell.canvas_x + cx);
            py = (int)((double)app.shell.canvas_y + cy - scroll_ + ch * 0.5);
            YAMD_CHECK(about_pixel(fb, 900, px + 1, py) != about_pixel(fb, 900, px + 5, py));
            free(fb);
        }
    }
    cui_input_text(ctx, "typed");
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "typed");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-SHELL-029: A menu command that stays in the same tab hands the keyboard
 * back to the canvas. Clicking a menu item clears CUI's focus (the item is not
 * focusable and takes no focus-stop); File > New is covered by TC-SHELL-028
 * because the new tab asks for focus itself, while Format > Bold stays in the
 * document - without the shell asking again the canvas would silently drop
 * every key until the text is clicked. */
static void case_menu_click_focus(void) {
    yamd_ui *ui = yamd_ui_create(900, 650, 1.0f);
    yamd_app app;
    cui_ctx *ctx;
    yamd_shell_command cmd;
    cui_rect fmt_r, item_r;
    const char *item_label = "Bold";
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    for (i = 0; i < (int)yamd_cmd_table_count; i++)
        if (yamd_cmd_table[i].id == YAMD_CMD_BOLD)
            item_label = yamd_i18n_tr(yamd_cmd_table[i].label);
    ctx = yamd_ui_ctx(ui);
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    for (i = 0; i < 3; i++) frame_once(&app, ui);
    YAMD_CHECK(cui_focused_id(ctx) == (cui_id)app.shell.canvas_id);
    cui_input_text(ctx, "hello");
    frame_once(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "hello");

    /* Format > Bold by mouse: open the menu, then click its first item. */
    fmt_r = titlebar_menu_rect(ctx, yamd_i18n_tr("Format"));
    YAMD_CHECK(fmt_r.w > 0.0f && fmt_r.h > 0.0f);
    (void)shell_click_at(&app, ui, fmt_r.x + fmt_r.w * 0.5f, fmt_r.y + fmt_r.h * 0.5f);
    for (i = 0; i < 12; i++) frame_once(&app, ui);
    item_r = new_file_menu_item_rect(ctx, yamd_i18n_tr("Format"), item_label);
    YAMD_CHECK(item_r.w > 0.0f && item_r.h > 0.0f);
    cmd = shell_click_at(&app, ui, item_r.x + item_r.w * 0.5f, item_r.y + item_r.h * 0.5f);
    YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);
    frame_once(&app, ui);
    YAMD_CHECK(cui_focused_id(ctx) == (cui_id)app.shell.canvas_id);
    YAMD_CHECK(cui_component_has_input(ctx, (cui_id)app.shell.canvas_id));

    /* The document types straight away, without clicking the text first. */
    {
        size_t before = strlen(yamd_doc_text(&app.doc));
        cui_input_text(ctx, "x");
        frame_once(&app, ui);
        YAMD_CHECK(strlen(yamd_doc_text(&app.doc)) == before + 1);
        YAMD_CHECK(strchr(yamd_doc_text(&app.doc), 'x') != NULL);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Longest contiguous vertical run at the scrollbar thumb's centre column whose
 * colour differs from the gutter just right of the thumb. A solid bar of >=25pt
 * cannot come from glyph edges; deleting the thumb draw makes this 0. */
static int doc_thumb_run(const unsigned char *fb, int width, float cx, float cy, float cw,
                         float ch, float *top_out, float *bot_out) {
    int x_th = (int)(cx + cw - 5.0f);
    int x_bg = (int)(cx + cw - 1.0f);
    int y0 = (int)(cy + 1.0f), y1 = (int)(cy + ch - 1.0f);
    int y, best = 0, best_s = -1, cur = 0, cur_s = 0;
    for (y = y0; y < y1; y++) {
        const unsigned char *a = fb + ((size_t)y * (size_t)width + (size_t)x_th) * 4u;
        const unsigned char *b = fb + ((size_t)y * (size_t)width + (size_t)x_bg) * 4u;
        int diff = abs((int)a[0] - (int)b[0]) + abs((int)a[1] - (int)b[1]) +
                   abs((int)a[2] - (int)b[2]);
        if (diff > 30) {
            if (cur == 0) cur_s = y;
            cur++;
            if (cur > best) {
                best = cur;
                best_s = cur_s;
            }
        } else {
            cur = 0;
        }
    }
    if (top_out) *top_out = best_s >= 0 ? (float)best_s : 0.0f;
    if (bot_out) *bot_out = best_s >= 0 ? (float)(best_s + best) : 0.0f;
    return best;
}

/* TC-SHELL-030: the document canvas shows a persistent vertical scrollbar
 * whenever content overflows (both WYSIWYG and source views), hides it for a
 * short document, tracks the scroll offset, and supports thumb drag and track
 * click without moving the caret or starting a text selection. */
static void case_doc_scrollbar(void) {
    int render_mode;
    for (render_mode = 0; render_mode <= 1; render_mode++) {
        yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
        yamd_app app;
        size_t cap = 3000u * 40u + 1u;
        char *text = (char *)malloc(cap);
        size_t used = 0;
        int i, n = 0, run;
        unsigned char *fb = (unsigned char *)malloc(800u * 600u * 4u);
        float top = 0.0f, bot = 0.0f, y_mid, before_scroll, x_bar;
        size_t caret0;

        YAMD_CHECK(ui != NULL && text != NULL && fb != NULL);
        if (!ui || !text || !fb) {
            yamd_ui_destroy(ui);
            free(text);
            free(fb);
            return;
        }
        for (i = 0; i < 3000; i++)
            used += (size_t)snprintf(text + used, cap - used,
                                     "row %04d some words in this line\n", i);
        yamd_app_init(&app);
        app.settings_path[0] = '\0';
        app.shell.render = render_mode;
        app.doc.caret = app.doc.anchor = 0;
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, used), 1);
        app.doc.caret = app.doc.anchor = 0;
        frame_once(&app, ui);
        frame_once(&app, ui);
        frame_once(&app, ui);

        YAMD_CHECK(app.shell.canvas_w > 100.0f && app.shell.canvas_h > 100.0f);
        memset(fb, 0, 800u * 600u * 4u);
        yamd_ui_render(ui, fb, 800, 600);
        run = doc_thumb_run(fb, 800, app.shell.canvas_x, app.shell.canvas_y, app.shell.canvas_w,
                            app.shell.canvas_h, &top, &bot);
        if (run < 26) yamd_test_note("render=%d thumb run=%d top=%.1f bot=%.1f canvas=%.1f,%.1f %.1fx%.1f",
                                     render_mode, run, top, bot, app.shell.canvas_x,
                                     app.shell.canvas_y, app.shell.canvas_w, app.shell.canvas_h);
        YAMD_CHECK(run >= 26);
        /* Idle thumb is a translucent foreground blend, not an opaque token
         * fill (cui_alpha on a raw CUI_COLOR_* token draws solid black). */
        {
            int mx = (int)(app.shell.canvas_x + app.shell.canvas_w - 5.0f);
            int my = (int)((top + bot) * 0.5f);
            const unsigned char *px = fb + ((size_t)my * 800u + (size_t)mx) * 4u;
            YAMD_CHECK((int)px[0] + (int)px[1] + (int)px[2] > 90);
        }

        /* Scrolling to mid-document moves the thumb down by half its track. */
        if (render_mode)
            (void)yamd_doc_view_scroll_to(&app.shell.view, yamd_doc_view_total_height(&app.shell.view) * 0.5);
        else
            (void)yamd_editor_scroll_by(&app.shell.editor, 50000.0f);
        frame_once(&app, ui);
        frame_once(&app, ui);
        {
            float top2 = 0.0f;
            memset(fb, 0, 800u * 600u * 4u);
            yamd_ui_render(ui, fb, 800, 600);
            run = doc_thumb_run(fb, 800, app.shell.canvas_x, app.shell.canvas_y,
                                app.shell.canvas_w, app.shell.canvas_h, &top2, &bot);
            YAMD_CHECK(run >= 26);
            YAMD_CHECK(top2 > top + 10.0f);
        }

        /* At the document end the thumb's bottom sits 3pt above the canvas bottom. */
        if (render_mode)
            (void)yamd_doc_view_scroll_to(&app.shell.view, 1e12);
        else
            (void)yamd_editor_scroll_by(&app.shell.editor, 1e12f);
        frame_once(&app, ui);
        frame_once(&app, ui);
        memset(fb, 0, 800u * 600u * 4u);
        yamd_ui_render(ui, fb, 800, 600);
        run = doc_thumb_run(fb, 800, app.shell.canvas_x, app.shell.canvas_y, app.shell.canvas_w,
                            app.shell.canvas_h, &top, &bot);
        YAMD_CHECK(run >= 26);
        YAMD_CHECK_NEAR(bot, app.shell.canvas_y + app.shell.canvas_h - 3.0f, 2.0);

        /* Thumb drag: moves the offset, leaves the caret and selection alone. */
        if (render_mode)
            (void)yamd_doc_view_scroll_to(&app.shell.view, 0.0);
        else
            (void)yamd_editor_scroll_by(&app.shell.editor, -1e12f);
        frame_once(&app, ui);
        frame_once(&app, ui);
        x_bar = app.shell.canvas_x + app.shell.canvas_w - 5.0f;
        memset(fb, 0, 800u * 600u * 4u);
        yamd_ui_render(ui, fb, 800, 600);
        doc_thumb_run(fb, 800, app.shell.canvas_x, app.shell.canvas_y, app.shell.canvas_w,
                      app.shell.canvas_h, &top, &bot);
        y_mid = (top + bot) * 0.5f;
        caret0 = app.doc.caret;
        before_scroll = render_mode ? (float)yamd_doc_view_scroll_y(&app.shell.view)
                                    : app.shell.editor.scroll_y;
        cui_input_mouse_move(yamd_ui_ctx(ui), x_bar, y_mid);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
        frame_once(&app, ui);
        cui_input_mouse_move(yamd_ui_ctx(ui), x_bar, y_mid + app.shell.canvas_h * 0.3f);
        frame_once(&app, ui);
        frame_once(&app, ui);
        {
            float after = render_mode ? (float)yamd_doc_view_scroll_y(&app.shell.view)
                                      : app.shell.editor.scroll_y;
            YAMD_CHECK(after > before_scroll + app.shell.canvas_h * 0.1f);
        }
        YAMD_CHECK_INT(app.doc.caret == caret0, 1);
        YAMD_CHECK_INT(app.doc.anchor == caret0, 1);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
        frame_once(&app, ui);
        YAMD_CHECK_INT(app.doc.caret == caret0, 1);

        /* Track click below the thumb jumps forward without moving the caret. */
        if (render_mode)
            (void)yamd_doc_view_scroll_to(&app.shell.view, 0.0);
        else
            (void)yamd_editor_scroll_by(&app.shell.editor, -1e12f);
        frame_once(&app, ui);
        cui_input_mouse_move(yamd_ui_ctx(ui), x_bar, app.shell.canvas_y + app.shell.canvas_h * 0.85f);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
        frame_once(&app, ui);
        cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
        frame_once(&app, ui);
        {
            float after = render_mode ? (float)yamd_doc_view_scroll_y(&app.shell.view)
                                      : app.shell.editor.scroll_y;
            YAMD_CHECK(after > 10.0f);
        }
        YAMD_CHECK_INT(app.doc.caret == caret0, 1);

        /* A short document that fits in the viewport draws no scrollbar. */
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "one\ntwo\nthree\n", 14), 1);
        app.doc.caret = app.doc.anchor = 0;
        frame_once(&app, ui);
        frame_once(&app, ui);
        memset(fb, 0, 800u * 600u * 4u);
        yamd_ui_render(ui, fb, 800, 600);
        n = doc_thumb_run(fb, 800, app.shell.canvas_x, app.shell.canvas_y, app.shell.canvas_w,
                          app.shell.canvas_h, NULL, NULL);
        YAMD_CHECK(n < 5);

        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        free(text);
        free(fb);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-SHELL-001", "界面上下文：应用外壳连续运行 3 帧并量出画布", 3, case_three_frames },
    { "TC-SHELL-002", "输入与绘制：注入文字后绘制的文字中包含它", 3, case_type_draws_text },
    { "TC-SHELL-003", "退格：注入退格后最后一个字消失", 3, case_backspace_removes },
    { "TC-SHELL-004", "窗口标题：以文件路径启动后标题等于文件名", 5, case_title_from_path },
    { "TC-SHELL-005", "窗口标题：新文档的标题为 Untitled", 1, case_title_untitled },
    { "TC-SHELL-006", "最小流程：注入一个字符并保存，文件末尾多出该字符", 5, case_type_and_save },
    { "TC-SHELL-007", "换行符：CRLF 文件打开后保持 CRLF", 1, case_newline_preserved },
    { "TC-SHELL-008", "光标位置：文档以换行结尾时光标仍在最后一行的末尾", 3, case_caret_at_trailing_break },
    { "TC-SHELL-009", "窗口按键：一次按下是一个入队事件，CUI 没有看到它", 3, case_window_key },
    { "TC-SHELL-010", "窗口滚轮：画布上的一档进队列并滚动文档，状态栏上的不动文档", 3, case_window_wheel },
    { "TC-SHELL-011", "窗口滚轮：默认视图（源码）滚得动，两端钳住，光标移动才跟随", 3, case_source_wheel },
    { "TC-SHELL-012", "真窗口滚轮：两种视图各滚一档，且一档只滚一档", 5, case_real_window_wheel },
    { "TC-SHELL-013", "快捷键：Ctrl+/ 切视图、Ctrl+S 保存，而画布没有吃掉这些键", 5, case_shortcuts },
    { "TC-SHELL-014", "点击定位：点在文字上光标就到那个字节，点在左边到段落开头", 4, case_click_caret },
    { "TC-SHELL-015", "源码视图：上下键按文件的行走，列保留；点击落在量出来的位置", 5, case_source_line_keys },
    { "TC-SHELL-016", "渲染视图：上下键走窗口自己的路由，光标跟着换行", 4, case_render_line_keys },
    { "TC-SHELL-017", "表格编辑：单元格有字、光标能停、左右跳过竖线、上下换行、输入落在格子里", 5, case_table_edit },
    { "TC-SHELL-018", "HOME/END：这一行的两端，Ctrl 才是文档的两端；翻页是一屏少一行", 5, case_source_home_page },
    { "TC-SHELL-019", "文档顶部：上键走回首行后停在页边距里，不是画布边缘的一个点", 4, case_top_of_document },
    { "TC-SHELL-020", "滚出视野的光标不画：不留下边缘的半截，上键在首行也把视图带回光标", 5, case_caret_scrolled_away },
    { "TC-SHELL-021", "选区（键盘）：Shift 扩展保留锚点、全选、输入/退格/Delete 替换、空行有宽度、HOME 两级", 5, case_selection_keys },
    { "TC-SHELL-022", "选区（鼠标）：拖动、双击选词、普通点击取消", 4, case_selection_mouse },
    { "TC-SHELL-023", "表格按键：Tab/Shift+Tab 走格、末格加行、格内折行上下留在格内", 5, case_table_tab },
    { "TC-SHELL-024", "剪贴板：复制/剪切/粘贴走快捷键与命令，换行按文档 EOL，坏 UTF-8 拒绝", 5, case_clipboard },
    { "TC-SHELL-025", "跨应用剪贴板：真窗口下 Ctrl+C 写系统剪贴板（CRLF），系统剪贴板内容 Ctrl+V 进文档", 4, case_clipboard_cross_app },
    { "TC-SHELL-026", "自绘标题栏：去掉系统标题栏，菜单栏与窗口按钮共处 40pt 标题栏行、标签页在其下；真窗口命中测试空白处为 HTCAPTION、最大化按钮为 HTMAXBUTTON、菜单为 HTCLIENT", 4, case_custom_title_bar },
    { "TC-SHELL-027", "关于 YaMD 弹窗：内嵌新标志（绿芽棕干，浅/深表面同图并随主题重建纹理）、名称与版本、GitHub 仓库地址链接（可点击打开）、中文标题与关闭按钮、模态守卫、Close/Esc 关闭并释放纹理", 4, case_about_dialog },
    { "TC-SHELL-028", "新建文件与切换标签：键盘菜单与鼠标点击 File > New、切换标签后画布自动拿回键盘焦点，无需点击即可直接输入", 4, case_new_file_focus },
    { "TC-SHELL-029", "菜单命令归还键盘：鼠标点击 Format > Bold（留在本文档的命令）后画布仍持有键盘，直接输入落在文档里", 4, case_menu_click_focus },
    { "TC-SHELL-030", "文档垂直滚动条：溢出时常显且随滚动映射、到底贴边，可拖滑块/点轨道且不动光标，短文档不画", 4, case_doc_scrollbar }
};

const yamd_test_suite yamd_suite_shell = { "shell", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
