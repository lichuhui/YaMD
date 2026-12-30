/* Application-level integration tests for round 186 gap closures: whole-line
 * clipboard and multi-format flavors, HTML vs plain paste, ':' emoji popup,
 * revert, fullscreen/topmost flags, table row/cell selection, code indent,
 * status bar word stats, and Markdown/math view & export options. */
#include "test.h"

#include "shell/app.h"
#include "shell/doc_view.h"
#include "shell/ui_cui.h"
#include "core/cmd.h"
#include "core/display.h"
#include "core/layout.h"
#include "core/md.h"
#include "core/text_util.h"
#include "service/i18n.h"
#include "service/image.h"
#include "service/io.h"
#include "service/version_history.h"
#include "service/keymap.h"
#include "service/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void frame_once(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static void frames(yamd_app *app, yamd_ui *ui, int n) {
    while (n-- > 0) frame_once(app, ui);
}

static int str_blank(const char *s) {
    return !s || !s[0];
}

static int write_disk_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    size_t n = strlen(text);
    if (!f) return 0;
    if (fwrite(text, 1, n, f) != n) {
        fclose(f);
        return 0;
    }
    return fclose(f) == 0;
}

static int recent_index_of(const yamd_recent_files *rf, const char *path) {
    int i;
    for (i = 0; i < rf->count; i++) {
        const char *p = yamd_recent_files_path_at(rf, i);
        if (p && strcmp(p, path) == 0) return i;
    }
    return -1;
}

static void case_line_copy_cut(void) {
    /* FR-WYS-016 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "alpha beta\ngamma\n";

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    frames(&app, ui, 2);

    /* Caret on line 2, no selection: Copy takes "gamma\n" with HTML/RTF and
     * leaves the text and caret alone. */
    app.doc.caret = app.doc.anchor = 13;
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COPY), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "gamma\n");
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "alpha beta") != NULL);
    YAMD_CHECK_INT((int)app.doc.caret, 13);
    YAMD_CHECK_INT(app.doc.modified, 0);

    /* Cut removes the whole line including its break and is one undo step. */
    app.doc.caret = app.doc.anchor = 12;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CUT), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "gamma\n");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha beta\n");
    YAMD_CHECK_INT((int)app.doc.caret, 11);
    YAMD_CHECK(yamd_doc_can_undo(&app.doc));
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* First line from its middle copies only line 1. */
    app.doc.caret = app.doc.anchor = 2;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COPY), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "alpha beta\n");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_copy_flavors_and_multi(void) {
    /* FR-CLIP-001 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "**bold** plain\n";

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    app.doc.anchor = 0;
    app.doc.caret = app.doc.len;
    frames(&app, ui, 2);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COPY), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), src);
    YAMD_CHECK(!str_blank(yamd_ui_clipboard_html(ui)));
    YAMD_CHECK(strstr(yamd_ui_clipboard_html(ui), "bold") != NULL);
    YAMD_CHECK(yamd_ui_clipboard_rtf(ui) != NULL && strncmp(yamd_ui_clipboard_rtf(ui), "{\\rtf1", 6) == 0);
    /* Copy leaves selection and document untouched. */
    YAMD_CHECK_INT((int)app.doc.anchor, 0);
    YAMD_CHECK_INT((int)app.doc.caret, (int)app.doc.len);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_copy_as_commands(void) {
    /* FR-CLIP-002 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "**bold** plain\n";

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    app.doc.anchor = 0;
    app.doc.caret = app.doc.len;
    frames(&app, ui, 2);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COPY_MARKDOWN), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), src);
    YAMD_CHECK(str_blank(yamd_ui_clipboard_html(ui)));

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COPY_HTML), 1);
    YAMD_CHECK(strstr(yamd_ui_clipboard(ui), "<") != NULL);
    YAMD_CHECK(strstr(yamd_ui_clipboard(ui), "bold") != NULL);
    YAMD_CHECK(strstr(yamd_ui_clipboard(ui), "**bold**") == NULL);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COPY), 1);
    YAMD_CHECK(!str_blank(yamd_ui_clipboard_html(ui)));
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COPY_UNSTYLED), 1);
    YAMD_CHECK(!str_blank(yamd_ui_clipboard_html(ui)));
    YAMD_CHECK(yamd_ui_clipboard_html(ui) == NULL || strstr(yamd_ui_clipboard_html(ui), "<style") == NULL);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COPY_PLAIN), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), src);
    YAMD_CHECK(str_blank(yamd_ui_clipboard_html(ui)));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_html_vs_plain_paste(void) {
    /* FR-CLIP-003 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *plain = "fallback plain";

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "", 0), 1);
    app.doc.caret = app.doc.anchor = 0;
    frames(&app, ui, 2);

    yamd_ui_clipboard_set_html_rtf(ui, plain, "<p>hello <b>world</b></p>", NULL);
    YAMD_CHECK(!str_blank(yamd_ui_clipboard_html(ui)));

    /* Rich paste in the rendered view prefers the HTML flavor. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PASTE), 1);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "hello") != NULL);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "world") != NULL);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "fallback") == NULL);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "*") != NULL);

    /* Paste as plain text ignores HTML. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "", 0), 1);
    app.doc.caret = app.doc.anchor = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PASTE_PLAIN), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), plain);

    /* Source mode paste stays plain even with HTML on the clipboard. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "", 0), 1);
    app.doc.caret = app.doc.anchor = 0;
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PASTE), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), plain);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_html_table_paste(void) {
    /* FR-TBL-007 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "", 0), 1);
    frames(&app, ui, 2);

    yamd_ui_clipboard_set_html_rtf(ui, "ignored plain",
                                   "<table><tr><th>H1</th><th>H2</th></tr>"
                                   "<tr><td>A</td><td>B</td></tr></table>", NULL);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PASTE), 1);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "H1") != NULL);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "A") != NULL);
    YAMD_CHECK(strchr(yamd_doc_text(&app.doc), '|') != NULL);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_emoji_popup_flow(void) {
    /* FR-WYS-018 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char chosen_utf8[16];
    char first_utf8[16];

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK(yamd_md_emoji_count_prefix("", 0) > 1);
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "", 0), 1);
    app.doc.caret = app.doc.anchor = 0;
    frames(&app, ui, 2);

    /* Typing ':' opens the popup; keys reach route_input via the frame loop. */
    yamd_ui_push_text(ui, ":");
    frames(&app, ui, 3);
    if (!app.shell.emoji_open) {
        /* Fallback diagnostic when focus routing needs an explicit frame. */
        yamd_ui_push_key(ui, YAMD_UI_KEY_ESCAPE, 0, 0, 0);
        frames(&app, ui, 1);
    }
    YAMD_CHECK_INT(app.shell.emoji_open, 1);
    if (app.shell.emoji_open) {
        YAMD_CHECK(app.shell.emoji_count > 1);
        snprintf(first_utf8, sizeof first_utf8, "%s", app.shell.emoji_utf8[0]);

        yamd_ui_push_key(ui, YAMD_UI_KEY_DOWN, 0, 0, 0);
        frames(&app, ui, 2);
        YAMD_CHECK_INT(app.shell.emoji_open, 1);
        YAMD_CHECK_INT(app.shell.emoji_sel, 1);
        snprintf(chosen_utf8, sizeof chosen_utf8, "%s", app.shell.emoji_utf8[app.shell.emoji_sel]);

        yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
        frames(&app, ui, 2);
        YAMD_CHECK_INT(app.shell.emoji_open, 0);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), chosen_utf8);
        YAMD_CHECK(strcmp(chosen_utf8, first_utf8) != 0);
        /* One undo restores the ':prefix' typed before Enter. */
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), ":");
    }

    /* Esc closes without changing text. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, ":", 1), 1);
    app.doc.caret = app.doc.anchor = 1;
    app.shell.emoji_open = 0;
    yamd_ui_push_text(ui, "s");
    frames(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.emoji_open, 1);
    yamd_ui_push_key(ui, YAMD_UI_KEY_ESCAPE, 0, 0, 0);
    frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.emoji_open, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), ":s");

    /* URLs like http:// never open the popup, and a non-matching prefix closes. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "http://", 7), 1);
    app.doc.caret = app.doc.anchor = 7;
    yamd_ui_push_text(ui, "s");
    frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.emoji_open, 0);

    /* Setting off closes an open popup on the next frame. */
    app.shell.emoji_open = 1;
    app.settings.emoji_autocomplete = 0;
    frame_once(&app, ui);
    YAMD_CHECK_INT(app.shell.emoji_open, 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_recent_files_integration(void) {
    /* FR-FILE-018 */
    yamd_app app;
    yamd_settings loaded;
    yamd_recent_files rf2;
    char dir[1024], fa[1100], fb[1100], cfg[1100];
    const char *pa, *pb;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(fa, sizeof fa, "%s/recent_a.md", dir);
    snprintf(fb, sizeof fb, "%s/recent_b.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    YAMD_CHECK_INT(write_disk_text(fa, "alpha file\n"), 1);
    YAMD_CHECK_INT(write_disk_text(fb, "beta file\n"), 1);

    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%.1000s", cfg);
    app.settings.recent_save_history = 1;
    yamd_recent_files_set_save_history(&app.recent, 1);

    YAMD_CHECK_INT(yamd_app_open(&app, fa), 1);
    YAMD_CHECK(app.recent.count >= 1);
    pa = yamd_recent_files_path_at(&app.recent, 0);
    YAMD_CHECK(pa != NULL && strstr(pa, "recent_a.md") != NULL);

    YAMD_CHECK_INT(yamd_app_open(&app, fb), 1);
    pb = yamd_recent_files_path_at(&app.recent, 0);
    YAMD_CHECK(pb != NULL && strstr(pb, "recent_b.md") != NULL);

    /* Persisted to config.jsonc via recent_files_json and loadable back. */
    YAMD_CHECK(strcmp(app.settings.recent_files_json, "[]") != 0);
    yamd_settings_defaults(&loaded);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    yamd_recent_files_init(&rf2);
    YAMD_CHECK_INT(yamd_recent_files_deserialize(&rf2, loaded.recent_files_json), 1);
    YAMD_CHECK_INT(rf2.count, app.recent.count);
    YAMD_CHECK_INT(recent_index_of(&rf2, app.recent.items[1].path), 1);

    /* Opt-out of saving history stops new entries. */
    app.settings.recent_save_history = 0;
    yamd_recent_files_set_save_history(&app.recent, 0);
    {
        int before = app.recent.count;
        YAMD_CHECK_INT(yamd_app_open(&app, fa), 1); /* already-open tab still selects */
        YAMD_CHECK_INT(yamd_recent_files_add(&app.recent, "Z:/should_not_record.md"), 0);
        YAMD_CHECK_INT(app.recent.count, before);
    }

    yamd_app_free(&app);
    yamd_test_temp_cleanup(dir);
}

static void case_revert_command(void) {
    /* FR-FILE-008 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char dir[1024], fa[1100];

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    /* Untitled document: revert is unavailable. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_REVERT), 0);

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(fa, sizeof fa, "%s/revert.md", dir);
    YAMD_CHECK_INT(write_disk_text(fa, "saved content\n"), 1);
    YAMD_CHECK_INT(yamd_app_open(&app, fa), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "saved content\n");

    app.doc.caret = app.doc.anchor = 0;
    YAMD_CHECK_INT(yamd_doc_insert(&app.doc, "DIRTY ", 6), 1);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "DIRTY") != NULL);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_REVERT), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "saved content\n");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_REVERT), 1);

    frames(&app, ui, 1);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static void case_fullscreen_topmost_keymap(void) {
    /* FR-WYS-006 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    yamd_keymap km;
    yamd_hotkey hk;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    frames(&app, ui, 1);

    yamd_keymap_init(&km);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("F11", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_lookup(&km, hk), YAMD_CMD_FULLSCREEN);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Shift+V", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_lookup(&km, hk), YAMD_CMD_PASTE_PLAIN);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_FULLSCREEN), 1);
    YAMD_CHECK_INT(app.shell.fullscreen, 1);
    YAMD_CHECK_INT(yamd_ui_fullscreen(ui), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_FULLSCREEN), 1);
    YAMD_CHECK_INT(app.shell.fullscreen, 0);
    YAMD_CHECK_INT(yamd_ui_fullscreen(ui), 0);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_ALWAYS_ON_TOP), 1);
    YAMD_CHECK_INT(app.shell.always_on_top, 1);
    YAMD_CHECK_INT(yamd_ui_always_on_top(ui), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_ALWAYS_ON_TOP), 1);
    YAMD_CHECK_INT(app.shell.always_on_top, 0);
    YAMD_CHECK_INT(yamd_ui_always_on_top(ui), 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_table_select_and_code_indent(void) {
    /* FR-TBL-008 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *tsrc = "| A | B |\n| --- | --- |\n| 11 | 22 |\n";
    size_t pos;
    size_t a = 0, b = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, tsrc, strlen(tsrc)), 1);
    pos = (size_t)(strstr(tsrc, "22") - tsrc) + 1;
    app.doc.caret = app.doc.anchor = pos;

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SELECT_LINE), 1);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK(a <= b && b - a == 11 && memcmp(yamd_doc_text(&app.doc) + a, "| 11 | 22 |", 11) == 0);

    app.doc.caret = app.doc.anchor = pos;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SELECT_STYLE_RANGE), 1);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK(a <= b && b - a == 2 && memcmp(yamd_doc_text(&app.doc) + a, "22", 2) == 0);

    /* FR-WYS-022 */
    {
        /* FR-WYS-022 */
        const char *csrc = "```c\nint x;\n```\n";
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, csrc, strlen(csrc)), 1);
        pos = (size_t)(strstr(csrc, "int") - csrc) + 1;
        app.doc.caret = app.doc.anchor = pos;
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CODE_INDENT), 1);
        YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "\n    int x;\n") != NULL);
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), csrc);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_status_bar_word_stats(void) {
    /* FR-FIND-004 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "hello world\n";

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.settings.reading_wpm = 500;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    app.doc.caret = app.doc.anchor = app.doc.len;
    app.shell.show_status_bar = 1;
    frames(&app, ui, 2);

    YAMD_CHECK_INT(app.shell.status_bar_built, 1);
    YAMD_CHECK_INT(app.shell.status_reading_wpm, 500);
    YAMD_CHECK_STR(app.shell.stats_label, "words: 2, chars: 12");

    /* Selecting a word switches the stats to the selection. */
    app.doc.anchor = 0;
    app.doc.caret = 5;
    frames(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.stats_label, "words: 1, chars: 5");

    /* Status bar stats translate to Chinese and refresh immediately on a
     * runtime language switch without any further edit. */
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    frames(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.stats_label, "词数：1，字符数：5");
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    frames(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.stats_label, "words: 1, chars: 5");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}


/* TC-M11A-017: on a large document the exact full-text word/char label is
 * already on the first frame (no one-beat-later background fill-in), while a
 * keystroke after that still debounces instead of scanning on the edit frame. */
static void case_large_doc_stats_first_frame(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    size_t unit_len, lines = 60000, big_len, i;
    char *big;
    yamd_text_stats st;
    char expected[128];
    const char *unit = "alpha beta gamma\n";

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    unit_len = strlen(unit);
    big_len = unit_len * lines;
    big = (char *)malloc(big_len + 1);
    YAMD_CHECK(big != NULL);
    if (!big) {
        yamd_ui_destroy(ui);
        return;
    }
    for (i = 0; i < lines; i++) memcpy(big + i * unit_len, unit, unit_len);
    big[big_len] = '\0';

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    yamd_i18n_set_language("en");
    app.shell.show_status_bar = 1;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, big, big_len), 1);
    app.doc.caret = app.doc.anchor = 0;

    /* The very first frame already carries the exact label, not an empty slot
     * waiting for a background job ~1.5s later. */
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_text_count_stats(big, big_len,
                                         app.shell.status_reading_wpm > 0 ? app.shell.status_reading_wpm : 400,
                                         &st),
                   1);
    snprintf(expected, sizeof expected, YAMD_T("words: %zu, chars: %zu"), st.words, st.chars);
    YAMD_CHECK(app.shell.stats_label[0] != '\0');
    YAMD_CHECK_STR(app.shell.stats_label, expected);

    /* Switching to another tab's document also fills the label on that tab's
     * first frame rather than clearing it and waiting. */
    app.shell.stats_tab_id = 0xdeadbeefu;
    frame_once(&app, ui);
    YAMD_CHECK_STR(app.shell.stats_label, expected);

    /* A small selection inside a huge document computes immediately on the
     * frame it appears. */
    app.doc.anchor = 0;
    app.doc.caret = 5;
    frame_once(&app, ui);
    YAMD_CHECK_STR(app.shell.stats_label, "words: 1, chars: 5");

    /* Back to the whole document and edit: the keystroke frame itself does not
     * pay a full-document scan (0.4s debounce); once due, the exact result is
     * computed synchronously without any background job. */
    app.doc.anchor = app.doc.caret = 0;
    YAMD_CHECK_INT(yamd_doc_insert(&app.doc, "z", 1), 1);
    frame_once(&app, ui);
    YAMD_CHECK_STR(app.shell.stats_label, "words: 1, chars: 5");
    app.shell.stats_next_due = 0.0; /* bypass debounce without touching the key */
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_text_count_stats(yamd_doc_text(&app.doc), app.doc.len,
                                         app.shell.status_reading_wpm > 0 ? app.shell.status_reading_wpm : 400,
                                         &st),
                   1);
    snprintf(expected, sizeof expected, YAMD_T("words: %zu, chars: %zu"), st.words, st.chars);
    YAMD_CHECK_STR(app.shell.stats_label, expected);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(big);
}

static int count_line_boxes(const yamd_box *b) {
    int n = 0;
    for (; b; b = b->next) {
        if (b->type == YAMD_BOX_LINE) n++;
        n += count_line_boxes(b->first_child);
    }
    return n;
}

static double first_line_right_edge(const yamd_box *b) {
    for (; b; b = b->next) {
        if (b->type == YAMD_BOX_LINE) {
            const yamd_box *c;
            double r = 0.0;
            for (c = b->first_child; c; c = c->next)
                if (c->x + c->w > r) r = c->x + c->w;
            return r;
        }
        {
            double sub = first_line_right_edge(b->first_child);
            if (sub > 0.0) return sub;
        }
    }
    return 0.0;
}


static char *read_small_file(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    char *b;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    b = (char *)malloc((size_t)n + 1);
    if (!b) {
        fclose(f);
        return NULL;
    }
    if ((size_t)n > 0 && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        fclose(f);
        return NULL;
    }
    b[n] = '\0';
    fclose(f);
    return b;
}

static void case_doc_remote_images_override(void) {
    /* FR-IMG-004 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    yamd_settings s;
    yamd_image_cache *ic;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(s.remote_images, 0);

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.doc.caret = app.doc.anchor = 0;
    frames(&app, ui, 2);
    ic = yamd_doc_view_image_cache(&app.shell.view);
    YAMD_CHECK(ic != NULL);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(ic), 0);
    YAMD_CHECK_INT(app.doc.remote_images_mode, -1);

    /* Per-document enable without turning global setting on. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_DOC_REMOTE_IMAGES), 1);
    YAMD_CHECK_INT(app.doc.remote_images_mode, 1);
    YAMD_CHECK_INT(app.settings.remote_images, 0);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(ic), 1);
    YAMD_CHECK_INT(yamd_app_remote_images_active(&app), 1);

    /* Per-document disable while global setting is on. */
    app.settings.remote_images = 1;
    app.doc.remote_images_mode = 0;
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(ic), 0);
    YAMD_CHECK_INT(yamd_app_remote_images_active(&app), 0);

    /* Follow global (-1) again and toggle back. */
    app.doc.remote_images_mode = -1;
    frame_once(&app, ui);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(ic), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_DOC_REMOTE_IMAGES), 1);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(ic), 0);

    /* A separate document defaults to following global (not affected). */
    {
        yamd_doc other;
        yamd_doc_init(&other);
        YAMD_CHECK_INT(other.remote_images_mode, -1);
        yamd_doc_free(&other);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    frames(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, 1);
    frame_once(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, 0);
    frames(app, ui, 2);
}

static void case_selection_toolbar(void) {
    /* FR-UI-007 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    yamd_settings s;
    cui_ctx *ctx;
    cui_rect r;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(s.selection_toolbar, 0);

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.settings.selection_toolbar = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "hello world\n", 12), 1);
    app.doc.anchor = 0;
    app.doc.caret = 5;
    frames(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.toolbar_visible, 0);

    app.settings.selection_toolbar = 1;
    frames(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.toolbar_visible, 1);

    ctx = yamd_ui_ctx(ui);
    cui_push_id(ctx, "selection-toolbar");
    r = cui_get_rect(ctx, cui_make_id(ctx, "Bold"));
    cui_pop_id(ctx);
    if (r.w <= 0.0f) r = cui_get_rect(ctx, cui_make_id(ctx, "Bold"));
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f) {
        click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        YAMD_CHECK_INT(app.shell.toolbar_cmd, 0);
        YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "**hello**") != NULL);
    }

    /* Collapsing the selection or disabling the setting hides the toolbar. */
    app.doc.anchor = app.doc.caret = app.doc.len;
    frames(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.toolbar_visible, 0);

    app.doc.anchor = 0;
    app.doc.caret = 3;
    app.settings.selection_toolbar = 0;
    frames(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.toolbar_visible, 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_version_history_local(void) {
    /* FR-FILE-009 */
    char dir[1024], store[1100], cfgp[1100], docp[1100];
    char paths[8][YAMD_VERSION_HISTORY_PATH_MAX];
    int i;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(store, sizeof store, "%s/vstore", dir);
    for (i = 0; i < 5; i++) {
        char body[8];
        snprintf(body, sizeof body, "v%d\n", i + 1);
        YAMD_CHECK_INT(yamd_version_history_record(store, "note-alpha.md", body, strlen(body), 3), 1);
    }
    YAMD_CHECK_INT(yamd_version_history_list(store, "note-alpha.md", paths, 8), 3);
    if (yamd_version_history_list(store, "note-alpha.md", paths, 8) == 3) {
        char *b0 = read_small_file(paths[0]);
        char *b1 = read_small_file(paths[1]);
        char *b2 = read_small_file(paths[2]);
        if (!b0 || !b1 || !b2 || strcmp(b0, "v5\n") != 0 || strcmp(b1, "v4\n") != 0 || strcmp(b2, "v3\n") != 0) {
            fprintf(stderr, "VH-DIAG p0=%s b0=[%s] | p1=%s b1=[%s] | p2=%s b2=[%s]\n",
                    paths[0], b0 ? b0 : "<null>", paths[1], b1 ? b1 : "<null>",
                    paths[2], b2 ? b2 : "<null>");
            fflush(stderr);
        }
        YAMD_CHECK(b0 && strcmp(b0, "v5\n") == 0);
        YAMD_CHECK(b1 && strcmp(b1, "v4\n") == 0);
        YAMD_CHECK(b2 && strcmp(b2, "v3\n") == 0);
        free(b0);
        free(b1);
        free(b2);
    }

    /* App-level saved versions persist in versions/ next to settings_path. */
    {
        yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
        yamd_app app;
        snprintf(cfgp, sizeof cfgp, "%s/config.jsonc", dir);
        snprintf(docp, sizeof docp, "%s/doc.md", dir);
        YAMD_CHECK(ui != NULL);
        yamd_app_init(&app);
        snprintf(app.settings_path, sizeof app.settings_path, "%.1000s", cfgp);
        YAMD_CHECK(write_disk_text(docp, "base\n"));
        YAMD_CHECK_INT(yamd_app_open(&app, docp), 1);

        app.doc.caret = app.doc.anchor = app.doc.len;
        YAMD_CHECK_INT(yamd_doc_insert(&app.doc, "one\n", 4), 1);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
        frames(&app, ui, 8);

        app.doc.caret = app.doc.anchor = app.doc.len;
        YAMD_CHECK_INT(yamd_doc_insert(&app.doc, "two\n", 4), 1);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
        frames(&app, ui, 8);

        snprintf(store, sizeof store, "%s/versions", dir);
        {
            int cnt = yamd_version_history_list(store, app.doc.path ? app.doc.path : docp, paths, 8);
            YAMD_CHECK(cnt >= 1);
            if (cnt >= 1) {
                char *b0 = read_small_file(paths[0]);
                YAMD_CHECK(b0 != NULL);
                if (b0) {
                    YAMD_CHECK(strstr(b0, "two") != NULL);
                    free(b0);
                }
            }
        }
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    }
    yamd_test_temp_cleanup(dir);
}

static void case_md_preserve_options(void) {
    /* FR-MD-004 */
    const char *src = "alpha\nbeta\n";
    yamd_md_options mopts;
    yamd_md_document *md;
    yamd_layout_options lopts;
    yamd_box *root;
    char *html = NULL, err[128];
    size_t html_len = 0;
    yamd_html_export_options ho;

    yamd_md_options_typora(&mopts);
    md = yamd_md_parse(src, strlen(src), &mopts);
    YAMD_CHECK(md != NULL);
    if (!md) return;

    yamd_layout_options_init(&lopts);
    lopts.width = 640.0;
    lopts.preserve_softbreak = 0;
    root = yamd_layout_document(md, &lopts);
    YAMD_CHECK(root != NULL);
    YAMD_CHECK_INT(count_line_boxes(root), 1);
    yamd_box_free(root);

    lopts.preserve_softbreak = 1;
    root = yamd_layout_document(md, &lopts);
    YAMD_CHECK(root != NULL);
    YAMD_CHECK_INT(count_line_boxes(root), 2);
    yamd_box_free(root);
    yamd_md_free(md);

    /* Space-run preservation widens a line with a 4-space run. */
    yamd_md_options_typora(&mopts);
    md = yamd_md_parse("a    b\n", 6, &mopts);
    YAMD_CHECK(md != NULL);
    if (md) {
        double r0, r1;
        yamd_layout_options_init(&lopts);
        lopts.width = 640.0;
        lopts.preserve_spaces = 0;
        root = yamd_layout_document(md, &lopts);
        r0 = root ? first_line_right_edge(root) : 0.0;
        yamd_box_free(root);
        lopts.preserve_spaces = 1;
        root = yamd_layout_document(md, &lopts);
        r1 = root ? first_line_right_edge(root) : 0.0;
        yamd_box_free(root);
        {
            yamd_md_document *md1 = yamd_md_parse("a b\n", 4, &mopts);
            double rs = 0.0;
            yamd_box *b1 = md1 ? yamd_layout_document(md1, &lopts) : NULL;
            lopts.preserve_spaces = 0;
            yamd_box_free(b1);
            b1 = md1 ? yamd_layout_document(md1, &lopts) : NULL;
            rs = b1 ? first_line_right_edge(b1) : 0.0;
            yamd_box_free(b1);
            YAMD_CHECK(r0 > rs);
            YAMD_CHECK(r1 >= r0);
            yamd_md_free(md1);
        }
        yamd_md_free(md);
    }

    /* Export options are independent of the editor options. */
    memset(&ho, 0, sizeof ho);
    ho.preserve_softbreak = 0;
    YAMD_CHECK_INT(yamd_export_html(src, strlen(src), &ho, &html, &html_len, err, sizeof err), 1);
    if (html) {
        YAMD_CHECK(strstr(html, "<br") == NULL);
        free(html);
    }
    ho.preserve_softbreak = 1;
    YAMD_CHECK_INT(yamd_export_html(src, strlen(src), &ho, &html, &html_len, err, sizeof err), 1);
    if (html) {
        YAMD_CHECK(strstr(html, "<br") != NULL);
        free(html);
    }

    memset(&ho, 0, sizeof ho);
    ho.preserve_spaces = 1;
    YAMD_CHECK_INT(yamd_export_html("a   b\n", 6, &ho, &html, &html_len, err, sizeof err), 1);
    if (html) {
        YAMD_CHECK(strstr(html, "&nbsp;") != NULL);
        free(html);
    }
}

static void case_math_options_and_defaults(void) {
    /* FR-MATH-002 */
    yamd_settings s;
    yamd_html_export_options ho;
    yamd_doc_view view;
    char *html = NULL, err[128];
    size_t html_len = 0;
    const char *dollar = "$x$";
    const char *paren = "\\(y+1\\)";

    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(s.markdown_inline_math, 0);
    YAMD_CHECK_INT(s.math_paren, 0);

    yamd_doc_view_init(&view);
    yamd_doc_view_set_md_math(&view, 0, 1);
    YAMD_CHECK_INT(view.md_inline_math, 0);
    YAMD_CHECK_INT(view.md_math_paren, 1);
    view.have_revision = 1;
    yamd_doc_view_set_md_math(&view, 1, 0);
    YAMD_CHECK_INT(view.md_inline_math, 1);
    YAMD_CHECK_INT(view.md_math_paren, 0);
    YAMD_CHECK_INT(view.have_revision, 0);
    yamd_doc_view_free(&view);

    memset(&ho, 0, sizeof ho);
    ho.inline_math_off = 1;
    YAMD_CHECK_INT(yamd_export_html(dollar, strlen(dollar), &ho, &html, &html_len, err, sizeof err), 1);
    if (html) {
        YAMD_CHECK(strstr(html, "<span class=\"math\">") == NULL);
        YAMD_CHECK(strstr(html, "$x$") != NULL);
        free(html);
    }

    ho.inline_math_off = 0;
    YAMD_CHECK_INT(yamd_export_html(dollar, strlen(dollar), &ho, &html, &html_len, err, sizeof err), 1);
    if (html) {
        YAMD_CHECK(strstr(html, "<span class=\"math\">") != NULL);
        free(html);
    }

    ho.math_paren = 1;
    YAMD_CHECK_INT(yamd_export_html(paren, strlen(paren), &ho, &html, &html_len, err, sizeof err), 1);
    if (html) {
        YAMD_CHECK(strstr(html, "<span class=\"math\">") != NULL);
        free(html);
    }

    ho.math_paren = 0;
    YAMD_CHECK_INT(yamd_export_html(paren, strlen(paren), &ho, &html, &html_len, err, sizeof err), 1);
    if (html) {
        YAMD_CHECK(strstr(html, "<span class=\"math\">") == NULL);
        free(html);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-M11A-001", "无选区复制/剪切作用于当前整行且一次撤销还原", 3, case_line_copy_cut },
    { "TC-M11A-002", "复制同时写入纯文本、HTML 片段与 RTF 剪贴板 flavor", 3, case_copy_flavors_and_multi },
    { "TC-M11A-003", "复制为 Markdown/HTML 代码/不带主题样式/纯文本四种命令 flavor 精确", 3, case_copy_as_commands },
    { "TC-M11A-004", "所见即所得粘贴优先 HTML 转 Markdown、纯文本粘贴与源码模式绕过 HTML", 3, case_html_vs_plain_paste },
    { "TC-M11A-005", "剪贴板 HTML 表格粘贴转为 GFM 表格源码", 3, case_html_table_paste },
    { "TC-M11A-006", "冒号 Emoji 补全弹窗打开、上下选择、回车单次撤销替换、Esc/URL/开关关闭", 3, case_emoji_popup_flow },
    { "TC-M11A-007", "打开文档写入最近文件列表并持久化 config.jsonc、关闭历史不记录", 3, case_recent_files_integration },
    { "TC-M11A-008", "回到已保存版本命令丢弃未保存修改并从磁盘重载、无路径拒绝", 3, case_revert_command },
    { "TC-M11A-009", "全屏 F11 与窗口置顶命令切换状态、UI 标志同步及默认键位表绑定", 3, case_fullscreen_topmost_keymap },
    { "TC-M11A-010", "表格内 Ctrl+L 选行、Ctrl+E 选单元格与代码块自动缩进命令", 3, case_table_select_and_code_indent },
    { "TC-M11A-011", "状态栏实时显示词数与字符数并支持选区统计和阅读速度设置同步", 3, case_status_bar_word_stats },
    { "TC-M11A-012", "编辑视图软换行/连续空格保留与 HTML 导出软换行/空格选项独立生效", 2, case_md_preserve_options },
    { "TC-M11A-013", "行内公式 $...$ 默认关闭设置、视图重解析选项与导出 $ / \\(...\\) 开关", 2, case_math_options_and_defaults },
    { "TC-M11A-014", "网络图片默认不加载、按文档覆盖开关优先于全局设置且不改变全局", 3, case_doc_remote_images_override },
    { "TC-M11A-015", "开启悬浮工具栏后选中文字显示格式按钮、点击加粗生效、取消选区隐藏", 3, case_selection_toolbar },
    { "TC-M11A-016", "本地版本快照跨保存保留最新在前、按上限淘汰旧版本且应用保存写入版本库", 2, case_version_history_local },
    { "TC-M11A-017", "状态栏大文档全文字数标签首帧即精确显示、切标签不空拍、编辑保留防抖、小选区即时", 3, case_large_doc_stats_first_frame }
};

const yamd_test_suite yamd_suite_m11_app = {
    "m11_app", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
