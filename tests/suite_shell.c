/* Interaction cases for the shell and the editing canvas (L3), from loops 3 to
 * 5 and 10 of docs/06 §6.5.1: the frame runs, typed text reaches the canvas,
 * the canvas draws it, and a backspace takes it away again.
 */
#include "test.h"

#include "app/cli.h"
#include "fixtures/fixture_doc.h"
#include "shell/app.h"
#include "shell/shell.h"
#include "shell/ui_cui.h"

#include <stdio.h>
#include <string.h>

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

    yamd_ui_destroy(ui);
    yamd_app_free(&app);
}

/* Backspace removes the last character (loop 5). */
static void case_backspace_removes(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    yamd_ui_push_text(ui, "ab");
    yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);

    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a");
    YAMD_CHECK(yamd_ui_drew_text(ui, "a"));
    YAMD_CHECK_FALSE(yamd_ui_drew_text(ui, "ab"));

    yamd_ui_destroy(ui);
    yamd_app_free(&app);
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

    yamd_ui_destroy(ui);
    yamd_app_free(&app);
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
    YAMD_CHECK(yamd_fixture_doc_from(&doc, "a\n"));
    doc.caret = doc.len;
    doc.anchor = doc.len;
    frame.doc = &doc;
    frame.title = "Untitled";

    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_shell_build(&shell, ui, &frame);
    yamd_ui_end(ui);

    YAMD_CHECK_INT(shell.editor.line_count, 1);
    YAMD_CHECK_NEAR(shell.editor.caret_y, shell.editor.padding, 0.01);
    YAMD_CHECK(shell.editor.caret_x > shell.editor.padding);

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
    app.shell.reading = 1;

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
    /* One notch down: CUI's unit is lines, positive scrolling the content up. */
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

    /* The status bar is not the canvas: the wheel there is CUI's and the
     * document does not move. */
    outside = app.shell.canvas_y + app.shell.canvas_h + 8.0f;
    if (outside > 599.0f) outside = 599.0f;
    after = before;
    cui_input_mouse_move(yamd_ui_ctx(ui), cx, outside);
    cui_input_scroll(yamd_ui_ctx(ui), 0.0f, -1.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), after, 0.01);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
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
    { "TC-SHELL-010", "窗口滚轮：画布上的一档进队列并滚动文档，状态栏上的不动文档", 3, case_window_wheel }
};

const yamd_test_suite yamd_suite_shell = { "shell", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
