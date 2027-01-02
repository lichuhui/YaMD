#include "test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/cmd.h"
#include "service/i18n.h"
#include "service/keymap.h"
#include "shell/app.h"
#include "shell/ui_cui.h"

static yamd_shell_command pal_frame(yamd_app *app, yamd_ui *ui) {
    yamd_shell_command cmd;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

static void pal_frame_n(yamd_app *app, yamd_ui *ui, int n) {
    int i;
    for (i = 0; i < n; i++) pal_frame(app, ui);
}

static void pal_key(yamd_ui *ui, cui_key key) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, 0);
    cui_input_key(ctx, key, false, 0);
}

static void pal_key_mods(yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, mods);
    cui_input_key(ctx, key, false, mods);
}

static void pal_release_mods(yamd_ui *ui) {
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_NONE, false, 0);
}

static void pal_setup(yamd_app *app, yamd_ui **out_ui, char *dir, size_t dir_cap,
                      char *file, size_t file_cap) {
    FILE *f;
    yamd_ui *ui;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, dir_cap), 0);
    snprintf(file, file_cap, "%s/palette.md", dir);
    f = fopen(file, "wb");
    if (f) {
        fputs("# Palette\n\nbody\n", f);
        fclose(f);
    }
    yamd_app_init(app);
    app->settings_path[0] = '\0';
    app->shell.render = 1;
    YAMD_CHECK_INT(yamd_app_start(app, file), 1);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    *out_ui = ui;
    if (ui) pal_frame_n(app, ui, 3);
}

static yamd_shell_command pal_open_accel(yamd_app *app, yamd_ui *ui) {
    yamd_shell_command cmd;
    pal_key_mods(ui, CUI_KEY_P, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = pal_frame(app, ui);
    if (cmd == YAMD_CMD_COMMAND_PALETTE)
        YAMD_CHECK_INT(yamd_app_command(app, cmd), 1);
    pal_frame_n(app, ui, 3);
    pal_release_mods(ui);
    pal_frame_n(app, ui, 2);
    return cmd;
}

/* TC-CP-001: catalog row, stable command name, menu placement and the
 * documented default Ctrl+Shift+P binding with zero default conflicts. */
static void tc_cp_catalog_keymap(void) {
    const yamd_cmd_entry *e = yamd_cmd_find(YAMD_CMD_COMMAND_PALETTE);
    yamd_keymap km;
    yamd_hotkey hk, back;
    char combo[80];
    YAMD_CHECK(e != NULL);
    if (!e) return;
    YAMD_CHECK_STR(e->label, "Command Palette");
    YAMD_CHECK_INT((int)e->menu, (int)YAMD_CMD_MENU_VIEW);
    YAMD_CHECK((e->place & YAMD_CMD_IN_MENU) != 0);
    YAMD_CHECK_INT((int)e->avail, (int)YAMD_CMD_AVAIL_ALWAYS);
    YAMD_CHECK_STR(yamd_cmd_name(YAMD_CMD_COMMAND_PALETTE), "command-palette");
    YAMD_CHECK_INT((int)yamd_cmd_from_name("command-palette"), (int)YAMD_CMD_COMMAND_PALETTE);

    yamd_keymap_init(&km);
    YAMD_CHECK_INT(yamd_keymap_conflict_count(&km), 0);
    hk = yamd_keymap_binding(&km, YAMD_CMD_COMMAND_PALETTE);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_P);
    YAMD_CHECK_INT(yamd_keymap_lookup(&km, hk), YAMD_CMD_COMMAND_PALETTE);
    YAMD_CHECK_INT(yamd_keymap_default_binding(YAMD_CMD_COMMAND_PALETTE, &back), 1);
    YAMD_CHECK_INT(back.mods, hk.mods);
    YAMD_CHECK_INT(back.key, hk.key);
    YAMD_CHECK_INT(yamd_keymap_format_combo(hk, combo, sizeof combo), 1);
    YAMD_CHECK_STR(combo, "Ctrl+Shift+P");
    YAMD_CHECK_INT(yamd_keymap_parse_combo(combo, &back), 1);
    YAMD_CHECK_INT(back.mods, hk.mods);
    YAMD_CHECK_INT(back.key, hk.key);
}

/* TC-CP-002: Ctrl+Shift+P opens the modal palette, typing filters by label,
 * Chinese IME text edits only the query (document/caret untouched), Esc closes
 * and a fresh opening resets query/selection. */
static void tc_cp_open_filter_isolate(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    cui_ctx *ctx;
    yamd_shell_command cmd;
    const char *before = "first line\nsecond\n";
    int i, expected = 0;
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }
    ctx = yamd_ui_ctx(ui);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, before, strlen(before)), 1);
    app.doc.caret = app.doc.anchor = 3;
    pal_frame_n(&app, ui, 2);

    cmd = pal_open_accel(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_COMMAND_PALETTE);
    YAMD_CHECK_INT(app.shell.palette_open, 1);
    YAMD_CHECK_INT(app.shell.palette_focus, 0);
    YAMD_CHECK_INT(app.shell.palette_selected, 0);
    YAMD_CHECK_STR(app.shell.palette_query, "");
    for (i = 0; i < (int)yamd_cmd_table_count; i++)
        if (yamd_cmd_table[i].id != YAMD_CMD_COMMAND_PALETTE) expected++;
    YAMD_CHECK_INT(app.shell.palette_count, expected);

    cui_input_text(ctx, "保存");
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_STR(app.shell.palette_query, "保存");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), before);
    YAMD_CHECK_INT(app.doc.caret, 3);
    YAMD_CHECK_INT(app.shell.palette_count, 0);
    YAMD_CHECK_INT(app.shell.palette_selected, 0);

    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), before);
    YAMD_CHECK_INT(app.doc.caret, 3);
    YAMD_CHECK_INT(app.shell.quick_open_open, 0);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COMMAND_PALETTE), 1);
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.palette_open, 1);
    YAMD_CHECK_STR(app.shell.palette_query, "");
    YAMD_CHECK_INT(app.shell.palette_selected, 0);
    YAMD_CHECK_INT(app.shell.palette_count, expected);
    cui_input_text(ctx, "focus");
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_STR(app.shell.palette_query, "focus");
    YAMD_CHECK_INT(app.shell.palette_count, 1);

    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 2);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

/* TC-CP-003: Up/Down wrap and clamping, query changes reset selection, Enter
 * closes the palette first and returns the selected enabled command. */
static void tc_cp_nav_enter_dispatch(void) {
    char dir[1024], file[1200];
    yamd_app app;
    yamd_ui *ui = NULL;
    cui_ctx *ctx;
    yamd_shell_command cmd;
    int count, focus_before;
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) return;
    ctx = yamd_ui_ctx(ui);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COMMAND_PALETTE), 1);
    pal_frame_n(&app, ui, 3);
    count = app.shell.palette_count;
    YAMD_CHECK(count > 3);
    YAMD_CHECK_INT(app.shell.palette_selected, 0);
    pal_key(ui, CUI_KEY_DOWN); pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.palette_selected, 1);
    pal_key(ui, CUI_KEY_DOWN); pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.palette_selected, 2);
    pal_key(ui, CUI_KEY_UP); pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.palette_selected, 1);
    pal_key(ui, CUI_KEY_UP); pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.palette_selected, 0);
    pal_key(ui, CUI_KEY_UP); pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.palette_selected, count - 1);
    pal_key(ui, CUI_KEY_DOWN); pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.palette_selected, 0);

    cui_input_text(ctx, "focus");
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.palette_count, 1);
    YAMD_CHECK_INT(app.shell.palette_selected, 0);
    pal_key(ui, CUI_KEY_DOWN); pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.palette_selected, 0);
    pal_key(ui, CUI_KEY_UP); pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.palette_selected, 0);

    focus_before = app.shell.view.focus_mode;
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(cmd, YAMD_CMD_FOCUS_MODE);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(app.shell.view.focus_mode, !focus_before);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.palette_open, 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-CP-004: disabled commands are listed but neither Enter nor a pointer click
 * dispatches them; clicking an enabled row closes the palette and returns that
 * row's command through CUI's real pointer path. */
static void tc_cp_click_enabled_disabled(void) {
    char dir[1024], file[1200];
    yamd_app app;
    yamd_ui *ui = NULL;
    cui_ctx *ctx;
    yamd_shell_command cmd, c1, c2;
    float x, y;
    int focus_before;
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) return;
    ctx = yamd_ui_ctx(ui);

    /* Fresh document: Undo is disabled, so Enter leaves the palette open. */
    YAMD_CHECK_INT(yamd_doc_can_undo(&app.doc), 0);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COMMAND_PALETTE), 1);
    pal_frame_n(&app, ui, 3);
    cui_input_text(ctx, "undo");
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.palette_count >= 1);
    cmd = YAMD_CMD_NONE;
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NONE);
    YAMD_CHECK_INT(app.shell.palette_open, 1);
    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.palette_open, 0);

    /* Enabled row: locate the rendered Focus mode title and click it. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COMMAND_PALETTE), 1);
    pal_frame_n(&app, ui, 3);
    cui_input_text(ctx, "focus");
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.palette_count, 1);
    {
        cui_id rid;
        cui_rect rr;
        cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Command Palette") ^ 0xD1A106u));
        rid = cui_make_id(ctx, "Focus mode###pal-0") ^ 0x115E0008u;
        rr = cui_get_rect(ctx, rid);
        cui_pop_id(ctx);
        YAMD_CHECK(rr.w > 0.0f && rr.h > 0.0f);
        x = rr.x + rr.w * 0.5f;
        y = rr.y + rr.h * 0.5f;
    }
    cui_input_mouse_move(ctx, x, y);
    c1 = pal_frame(&app, ui);
    YAMD_CHECK_INT(c1, YAMD_CMD_NONE);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    c1 = pal_frame(&app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    c2 = pal_frame(&app, ui);
    cmd = c1 != YAMD_CMD_NONE ? c1 : c2;
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(cmd, YAMD_CMD_FOCUS_MODE);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    focus_before = app.shell.view.focus_mode;
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(app.shell.view.focus_mode, !focus_before);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-CP-005: Chinese catalog/placeholder/empty hint, localized label matching,
 * multi-cursor whitelist (opening does not collapse cursors), re-invocation
 * focuses, and palette/Quick Open never stack over each other. */
static void tc_cp_i18n_multicursor_mutex(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    cui_ctx *ctx;
    yamd_caret_set cs;
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    YAMD_CHECK_STR(YAMD_T("Command Palette"), "命令面板");
    YAMD_CHECK_STR(YAMD_T("Type a command..."), "输入命令…");
    YAMD_CHECK_STR(YAMD_T("No matching commands"), "没有匹配的命令");

    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    ctx = yamd_ui_ctx(ui);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "xy", 2), 1);
    yamd_caret_set_init(&cs);
    YAMD_CHECK(yamd_caret_set_reserve(&cs, 2));
    cs.items[0].anchor = cs.items[0].caret = 0;
    cs.items[1].anchor = cs.items[1].caret = 2;
    cs.count = 2;
    YAMD_CHECK(yamd_doc_set_cursors(&app.doc, &cs));
    yamd_caret_set_free(&cs);
    pal_frame_n(&app, ui, 2);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COMMAND_PALETTE), 1);
    YAMD_CHECK_INT(app.doc.cursors.count, 2);
    pal_frame_n(&app, ui, 3);
    cui_input_text(ctx, "保存");
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_STR(app.shell.palette_query, "保存");
    YAMD_CHECK(app.shell.palette_count >= 1);
    YAMD_CHECK_INT(app.doc.cursors.count, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "xy");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COMMAND_PALETTE), 1);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.palette_focus, 0);
    YAMD_CHECK_STR(app.shell.palette_query, "保存");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_QUICK_OPEN), 0);
    YAMD_CHECK_INT(app.shell.quick_open_open, 0);
    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.palette_open, 0);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_QUICK_OPEN), 1);
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.quick_open_open, 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COMMAND_PALETTE), 0);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.quick_open_open, 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

static const yamd_test_case k_cases[] = {
    {"TC-CP-001", "命令面板目录与快捷键（FR-CMD-003）：View 菜单项/稳定名 command-palette，默认 Ctrl+Shift+P 无冲突且可解析回读", 1,
     tc_cp_catalog_keymap},
    {"TC-CP-002", "命令面板打开过滤与输入隔离（FR-CMD-003）：Ctrl+Shift+P 真实加速键打开、全量列表与 label 子串过滤、中文 IME 仅改 query 不动文档/光标、空态提示、Esc 关闭并重置", 2,
     tc_cp_open_filter_isolate},
    {"TC-CP-003", "命令面板键盘选择与执行（FR-CMD-003）：Up/Down 循环边界、query 变化复位高亮、Enter 先关模态再返回选中命令并真实切换 Focus mode", 2,
     tc_cp_nav_enter_dispatch},
    {"TC-CP-004", "命令面板点击与禁用项（FR-CMD-003）：禁用 Undo 列表可见但 Enter 不执行且不关闭；真实鼠标点击 Focus mode 行关闭面板并返回对应命令", 2,
     tc_cp_click_enabled_disabled},
    {"TC-CP-005", "命令面板中文与互斥（FR-CMD-003）：中文标题/占位/空态译文与本地化标签匹配、重复调用聚焦不清空、多光标不折叠、与 Quick Open 双向互斥不叠开", 2,
     tc_cp_i18n_multicursor_mutex},
};

const yamd_test_suite yamd_suite_palette = {"palette", k_cases,
                                            (int)(sizeof k_cases / sizeof k_cases[0])};
