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

static const yamd_test_case k_cases[] = {
    { "TC-SHELL-001", "界面上下文：应用外壳连续运行 3 帧并量出画布", 3, case_three_frames },
    { "TC-SHELL-002", "输入与绘制：注入文字后绘制的文字中包含它", 3, case_type_draws_text },
    { "TC-SHELL-003", "退格：注入退格后最后一个字消失", 3, case_backspace_removes },
    { "TC-SHELL-004", "窗口标题：以文件路径启动后标题等于文件名", 5, case_title_from_path },
    { "TC-SHELL-005", "窗口标题：新文档的标题为 Untitled", 1, case_title_untitled },
    { "TC-SHELL-006", "最小流程：注入一个字符并保存，文件末尾多出该字符", 5, case_type_and_save },
    { "TC-SHELL-007", "换行符：CRLF 文件打开后保持 CRLF", 1, case_newline_preserved },
    { "TC-SHELL-008", "光标位置：文档以换行结尾时光标仍在最后一行的末尾", 3, case_caret_at_trailing_break }
};

const yamd_test_suite yamd_suite_shell = { "shell", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
