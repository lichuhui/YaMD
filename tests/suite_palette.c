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

    cui_input_text(ctx, "保存zzz");
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_STR(app.shell.palette_query, "保存zzz");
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

    /* Fresh document: Undo is disabled. Query changes park selection on the
     * first enabled result, so force the cursor onto the disabled Undo row:
     * Enter must still refuse and keep the palette open. */
    YAMD_CHECK_INT(yamd_doc_can_undo(&app.doc), 0);
    YAMD_CHECK_INT(yamd_shell_palette_command_enabled(&app.shell, ui, &app.doc,
                                                      YAMD_CMD_UNDO), 0);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_COMMAND_PALETTE), 1);
    pal_frame_n(&app, ui, 3);
    cui_input_text(ctx, "undo");
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.palette_count >= 1);
    YAMD_CHECK_INT(app.shell.palette_results[0], YAMD_CMD_UNDO);
    app.shell.palette_selected = 0;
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


static void pal_search(yamd_app *app, yamd_ui *ui, const char *query) {
    if (app->shell.palette_open) {
        pal_key(ui, CUI_KEY_ESCAPE);
        pal_frame_n(app, ui, 2);
        YAMD_CHECK_INT(app->shell.palette_open, 0);
    }
    YAMD_CHECK_INT(yamd_app_command(app, YAMD_CMD_COMMAND_PALETTE), 1);
    pal_frame_n(app, ui, 3);
    if (query && query[0]) {
        cui_input_text(yamd_ui_ctx(ui), query);
        pal_frame_n(app, ui, 3);
    }
}

static int pal_results_has(const yamd_app *app, yamd_command cmd) {
    int i;
    for (i = 0; i < app->shell.palette_count; i++)
        if (app->shell.palette_results[i] == (int)cmd) return 1;
    return 0;
}

/* TC-CP-101: every non-palette catalog row is collected once, blank query keeps
 * catalog order, and the Step 06 backlinks command is present in the catalog. */
static void tc_cp101_collect_all(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    const yamd_cmd_entry *bl;
    int expected = 0, i, k = 0, backlinks_seen = 0;
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }
    bl = yamd_cmd_find(YAMD_CMD_SIDEBAR_BACKLINKS);
    YAMD_CHECK(bl != NULL);
    if (bl) {
        YAMD_CHECK_STR(bl->label, "Backlinks");
        YAMD_CHECK_STR(yamd_cmd_name(YAMD_CMD_SIDEBAR_BACKLINKS), "sidebar-backlinks");
        YAMD_CHECK_INT((int)bl->avail, (int)YAMD_CMD_AVAIL_ALWAYS);
    }
    for (i = 0; i < (int)yamd_cmd_table_count; i++) {
        if (yamd_cmd_table[i].id != YAMD_CMD_COMMAND_PALETTE) expected++;
        if (!yamd_cmd_name(yamd_cmd_table[i].id) || !yamd_cmd_name(yamd_cmd_table[i].id)[0])
            YAMD_CHECK(0);
        YAMD_CHECK_INT((int)yamd_cmd_from_name(yamd_cmd_name(yamd_cmd_table[i].id)),
                       (int)yamd_cmd_table[i].id);
    }
    pal_search(&app, ui, "");
    YAMD_CHECK_INT(app.shell.palette_count, expected);
    for (i = 0; i < app.shell.palette_count; i++) {
        YAMD_CHECK(app.shell.palette_results[i] != (int)YAMD_CMD_COMMAND_PALETTE);
        if (app.shell.palette_results[i] == (int)YAMD_CMD_SIDEBAR_BACKLINKS)
            backlinks_seen = 1;
    }
    for (i = 0; i < (int)yamd_cmd_table_count; i++) {
        if (yamd_cmd_table[i].id == YAMD_CMD_COMMAND_PALETTE) continue;
        if (k < app.shell.palette_count)
            YAMD_CHECK_INT(app.shell.palette_results[k], (int)yamd_cmd_table[i].id);
        k++;
    }
    YAMD_CHECK_INT(k, expected);
    YAMD_CHECK_INT(backlinks_seen, 1);
    YAMD_CHECK_INT(app.shell.palette_results[0] != app.shell.palette_results[1], 1);
    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 2);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

/* TC-CP-102: context-only rows and export formats hidden from the custom menu
 * are collected; palette availability relaxes only the export-menu visibility
 * rule; a stack-built AVAIL_LATER row stays disabled. */
static void tc_cp102_hidden_context_later(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    yamd_shell_command cmd;
    const yamd_cmd_entry *ctx = NULL;
    yamd_cmd_entry later;
    int i, fmt;
    unsigned char old_shown;
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }
    for (i = 0; i < (int)yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *e = &yamd_cmd_table[i];
        if ((e->place & YAMD_CMD_IN_CONTEXT) && !(e->place & YAMD_CMD_IN_MENU)) {
            ctx = e;
            break;
        }
    }
    YAMD_CHECK(ctx != NULL);
    if (ctx) {
        pal_search(&app, ui, ctx->label);
        YAMD_CHECK(pal_results_has(&app, ctx->id));
        YAMD_CHECK_INT(app.shell.palette_results[0], (int)ctx->id);
        YAMD_CHECK_INT(yamd_shell_palette_command_enabled(&app.shell, ui, &app.doc,
                                                          ctx->id), 1);
    }

    fmt = yamd_cmd_export_format(YAMD_CMD_EXPORT_EPUB);
    YAMD_CHECK(fmt >= 0);
    old_shown = app.shell.export_menu.shown[fmt];
    app.shell.export_menu.shown[fmt] = 0;
    YAMD_CHECK_INT(yamd_shell_command_enabled(&app.shell, ui, &app.doc,
                                               YAMD_CMD_EXPORT_EPUB), 0);
    YAMD_CHECK_INT(yamd_shell_palette_command_enabled(&app.shell, ui, &app.doc,
                                                      YAMD_CMD_EXPORT_EPUB), 1);
    pal_search(&app, ui, "ePub");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_EXPORT_EPUB));
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_EXPORT_EPUB);
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(cmd, YAMD_CMD_EXPORT_EPUB);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    app.shell.export_menu.shown[fmt] = old_shown;

    memset(&later, 0, sizeof later);
    later.id = YAMD_CMD_NEW;
    later.label = "Later";
    later.avail = YAMD_CMD_AVAIL_LATER;
    YAMD_CHECK_INT(yamd_shell_palette_entry_enabled(&app.shell, ui, &app.doc, &later), 0);
    later.avail = YAMD_CMD_AVAIL_ALWAYS;
    YAMD_CHECK_INT(yamd_shell_palette_entry_enabled(&app.shell, ui, &app.doc, &later), 1);
    later.avail = YAMD_CMD_AVAIL_SELECTION;
    YAMD_CHECK_INT(yamd_shell_palette_entry_enabled(&app.shell, ui, &app.doc, &later), 0);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

/* TC-CP-103: read-only disables edits in the palette, arrows skip disabled
 * rows, Enter and a real pointer click on disabled Bold do nothing and keep
 * the palette open; Undo/Redo require history; Backlinks stays executable. */
static void tc_cp103_disabled_readonly(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    cui_ctx *ctx;
    yamd_shell_command cmd;
    const char *before = "hello";
    int i, sel_cmd;
    float x = 0.0f, y = 0.0f;
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }
    ctx = yamd_ui_ctx(ui);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, before, strlen(before)), 1);
    app.doc.anchor = app.doc.caret = 0;
    app.doc.readonly_user = 1;
    pal_frame_n(&app, ui, 2);

    YAMD_CHECK_INT(yamd_doc_can_undo(&app.doc), 0);
    YAMD_CHECK_INT(yamd_doc_can_redo(&app.doc), 0);
    YAMD_CHECK_INT(yamd_shell_palette_command_enabled(&app.shell, ui, &app.doc,
                                                      YAMD_CMD_UNDO), 0);
    YAMD_CHECK_INT(yamd_shell_palette_command_enabled(&app.shell, ui, &app.doc,
                                                      YAMD_CMD_REDO), 0);
    YAMD_CHECK_INT(yamd_shell_palette_command_enabled(&app.shell, ui, &app.doc,
                                                      YAMD_CMD_BOLD), 0);
    YAMD_CHECK_INT(yamd_shell_palette_command_enabled(&app.shell, ui, &app.doc,
                                                      YAMD_CMD_SIDEBAR_BACKLINKS), 1);

    pal_search(&app, ui, "");
    YAMD_CHECK(app.shell.palette_count > 0);
    for (i = 0; i < 10; i++) {
        sel_cmd = app.shell.palette_results[app.shell.palette_selected];
        YAMD_CHECK_INT(yamd_shell_palette_command_enabled(&app.shell, ui, &app.doc,
                                                          (yamd_command)sel_cmd), 1);
        pal_key(ui, CUI_KEY_DOWN);
        pal_frame_n(&app, ui, 1);
    }

    pal_search(&app, ui, "Bold");
    YAMD_CHECK(app.shell.palette_count >= 1);
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_BOLD);
    app.shell.palette_selected = 0;
    pal_frame(&app, ui);
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NONE);
    YAMD_CHECK_INT(app.shell.palette_open, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), before);

    {
        cui_id rid;
        cui_rect rr;
        cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Command Palette") ^ 0xD1A106u));
        rid = cui_make_id(ctx, "Bold###pal-0") ^ 0x115E0008u;
        rr = cui_get_rect(ctx, rid);
        cui_pop_id(ctx);
        YAMD_CHECK(rr.w > 0.0f && rr.h > 0.0f);
        x = rr.x + rr.w * 0.5f;
        y = rr.y + rr.h * 0.5f;
    }
    cui_input_mouse_move(ctx, x, y);
    pal_frame(&app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    cmd = pal_frame(&app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    if (cmd == YAMD_CMD_NONE) cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NONE);
    YAMD_CHECK_INT(app.shell.palette_open, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), before);

    pal_search(&app, ui, "Backlinks");
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_SIDEBAR_BACKLINKS);
    YAMD_CHECK_INT(yamd_shell_palette_command_enabled(&app.shell, ui, &app.doc,
                                                      YAMD_CMD_SIDEBAR_BACKLINKS), 1);
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SIDEBAR_BACKLINKS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_BACKLINKS);
    YAMD_CHECK(app.sidebar.visible != 0);

    app.doc.readonly_user = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

/* TC-CP-104: ranked matching across English/Chinese labels, kebab/spaced names,
 * aliases, multi-term AND and stable ordering. */
static void tc_cp104_search_ranking(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    int snap[YAMD_CMD_COUNT], snap_count, i;
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }

    pal_search(&app, ui, "quick open");
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_QUICK_OPEN);

    pal_search(&app, ui, "codeblock");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_CODE_BLOCK));
    pal_search(&app, ui, "code block");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_CODE_BLOCK));

    pal_search(&app, ui, "table insert");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_TABLE_INSERT_ROW));
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_TABLE_INSERT_COL));
    snap_count = app.shell.palette_count;
    YAMD_CHECK(snap_count > 0 && snap_count <= (int)YAMD_CMD_COUNT);
    for (i = 0; i < snap_count; i++) snap[i] = app.shell.palette_results[i];
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.palette_count, snap_count);
    for (i = 0; i < snap_count; i++)
        YAMD_CHECK_INT(app.shell.palette_results[i], snap[i]);

    pal_search(&app, ui, "insert table");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_TABLE_INSERT_ROW));
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_TABLE_INSERT_COL));
    YAMD_CHECK_INT(app.shell.palette_count, snap_count);
    for (i = 0; i < snap_count; i++)
        YAMD_CHECK_INT(app.shell.palette_results[i], snap[i]);

    /* Chinese UI: English labels still match, Chinese fragments match, aliases
     * find Bold, and two-term Chinese search finds the insert-row command. */
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    pal_search(&app, ui, "quick open");
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_QUICK_OPEN);
    pal_search(&app, ui, "focus mode");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_FOCUS_MODE));
    pal_search(&app, ui, "保存");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_SAVE));
    pal_search(&app, ui, "加粗");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_BOLD));
    pal_search(&app, ui, "插入行");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_TABLE_INSERT_ROW));
    pal_search(&app, ui, "插入 表格");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_TABLE_INSERT_ROW));

    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_search(&app, ui, "focus");
    YAMD_CHECK_INT(app.shell.palette_count, 1);
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_FOCUS_MODE);
    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 2);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

/* TC-CP-105: the palette row shortcut comes from the live keymap binding and
 * format combination, tracks rebinding, and hides an unbound command. */
static void tc_cp105_dynamic_shortcut(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    yamd_keymap km;
    yamd_hotkey hk, active;
    char want[40], got[40];
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }
    km = *yamd_shell_keymap(&app.shell);
    hk.mods = YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT;
    hk.key = YAMD_HOTKEY_KEY_B;
    yamd_keymap_set(&km, YAMD_CMD_BOLD, hk);
    yamd_shell_set_keymap(&app.shell, &km);

    active = yamd_keymap_binding(&app.shell.keymap, YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_keymap_format_combo(active, want, sizeof want), 1);
    YAMD_CHECK_STR(want, "Ctrl+Alt+B");
    YAMD_CHECK_INT(yamd_shell_palette_shortcut_text(&app.shell, YAMD_CMD_BOLD,
                                                    got, sizeof got), 1);
    YAMD_CHECK_STR(got, want);

    pal_search(&app, ui, "Bold");
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_BOLD);
    pal_frame_n(&app, ui, 2);
    active = yamd_keymap_binding(&app.shell.keymap, YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_keymap_format_combo(active, want, sizeof want), 1);
    YAMD_CHECK_STR(want, "Ctrl+Alt+B");
    YAMD_CHECK_INT(yamd_shell_palette_shortcut_text(&app.shell, YAMD_CMD_BOLD,
                                                    got, sizeof got), 1);
    YAMD_CHECK_STR(got, want);

    hk.mods = 0;
    hk.key = YAMD_HOTKEY_KEY_NONE;
    yamd_keymap_set(&km, YAMD_CMD_BOLD, hk);
    yamd_shell_set_keymap(&app.shell, &km);
    YAMD_CHECK_INT(yamd_shell_palette_shortcut_text(&app.shell, YAMD_CMD_BOLD,
                                                    got, sizeof got), 0);
    YAMD_CHECK_STR(got, "");
    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 2);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

/* TC-CP-106: palette execution closes first, applies Bold, undoes cleanly and
 * returns keyboard focus to the canvas so the next typed character lands. */
static void tc_cp106_execute_bold_focus(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    yamd_shell_command cmd;
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "hello", 5), 1);
    app.doc.anchor = 0;
    app.doc.caret = 5;
    pal_frame_n(&app, ui, 2);
    pal_search(&app, ui, "Bold");
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_BOLD);
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "**hello**");
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDO), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "hello");
    app.doc.anchor = app.doc.caret = 5;
    pal_frame_n(&app, ui, 2);
    yamd_ui_push_text(ui, "X");
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "helloX");
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

/* TC-CP-107: palette dispatch chains into Quick Open and Preferences, and the
 * Step 06 Backlinks command opens its sidebar panel. */
static void tc_cp107_execute_modal_and_backlinks(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    yamd_shell_command cmd;
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }

    pal_search(&app, ui, "Quick open");
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_QUICK_OPEN);
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(cmd, YAMD_CMD_QUICK_OPEN);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(app.shell.quick_open_open, 1);
    pal_frame_n(&app, ui, 2);
    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.quick_open_open, 0);

    pal_search(&app, ui, "Preferences");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_PREFERENCES));
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_PREFERENCES);
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(cmd, YAMD_CMD_PREFERENCES);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(app.shell.preferences_open, 1);
    pal_frame_n(&app, ui, 2);
    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.preferences_open, 0);

    pal_search(&app, ui, "Backlinks");
    YAMD_CHECK_INT(app.shell.palette_results[0], (int)YAMD_CMD_SIDEBAR_BACKLINKS);
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SIDEBAR_BACKLINKS);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_BACKLINKS);
    YAMD_CHECK(app.sidebar.visible != 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

/* TC-CP-109: real Ctrl+Shift+P shortcut on a multi-selection set: opening and
 * Esc keep every caret/selection untouched; choosing Bold via the palette
 * executes, folds to the primary selection and edits only that one. */
static void tc_cp109_multicursor_shortcut_escape_bold(void) {
    char dir[1024], file[1200], oldlang[64];
    yamd_app app;
    yamd_ui *ui = NULL;
    yamd_caret_set cs;
    yamd_shell_command cmd;
    char *slash_doc;
    snprintf(oldlang, sizeof oldlang, "%s", yamd_i18n_language());
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    pal_setup(&app, &ui, dir, sizeof dir, file, sizeof file);
    if (!ui) { YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "aa\nbb", 5), 1);
    yamd_caret_set_init(&cs);
    YAMD_CHECK(yamd_caret_set_reserve(&cs, 2));
    cs.items[0].anchor = 0; cs.items[0].caret = 2;
    cs.items[1].anchor = 3; cs.items[1].caret = 5;
    cs.count = 2;
    YAMD_CHECK(yamd_doc_set_cursors(&app.doc, &cs));
    yamd_caret_set_free(&cs);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.doc.cursors.count, 2);

    cmd = pal_open_accel(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_COMMAND_PALETTE);
    YAMD_CHECK_INT(app.shell.palette_open, 1);
    YAMD_CHECK_INT(app.doc.cursors.count, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "aa\nbb");
    pal_key(ui, CUI_KEY_ESCAPE);
    pal_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.palette_open, 0);
    YAMD_CHECK_INT(app.doc.cursors.count, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "aa\nbb");

    /* Palette Bold is outside the multi whitelist: primary selection gets it. */
    pal_search(&app, ui, "Bold");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_BOLD));
    app.shell.palette_selected = 0;
    for (int i = 0; i < app.shell.palette_count; i++)
        if (app.shell.palette_results[i] == (int)YAMD_CMD_BOLD)
            app.shell.palette_selected = i;
    pal_frame(&app, ui);
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.doc.cursors.count, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "**aa**\nbb");

    /* Slash insertion and a palette Heading 1 are independent undo steps. */
    (void)yamd_doc_set_text(&app.doc, "", 0);
    app.doc.caret = app.doc.anchor = 0;
    pal_frame_n(&app, ui, 2);
    yamd_ui_push_text(ui, "/");
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.slash_open, 1);
    yamd_ui_push_text(ui, "divider");
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.slash_match_count >= 1);
    yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.slash_open, 0);
    slash_doc = (char *)malloc(strlen(yamd_doc_text(&app.doc)) + 1);
    YAMD_CHECK(slash_doc != NULL);
    if (!slash_doc) { yamd_app_free(&app); yamd_ui_destroy(ui); yamd_test_temp_cleanup(dir); YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1); return; }
    strcpy(slash_doc, yamd_doc_text(&app.doc));
    YAMD_CHECK(strstr(slash_doc, "---") != NULL);
    pal_search(&app, ui, "Code Block");
    YAMD_CHECK(pal_results_has(&app, YAMD_CMD_CODE_BLOCK));
    app.shell.palette_selected = 0;
    for (int i = 0; i < app.shell.palette_count; i++)
        if (app.shell.palette_results[i] == (int)YAMD_CMD_CODE_BLOCK)
            app.shell.palette_selected = i;
    pal_frame(&app, ui);
    pal_key(ui, CUI_KEY_ENTER);
    cmd = pal_frame(&app, ui);
    pal_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(cmd, YAMD_CMD_CODE_BLOCK);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK(strcmp(yamd_doc_text(&app.doc), slash_doc) != 0);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "```") != NULL);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDO), 1);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), slash_doc);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDO), 1);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "/divider");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDO), 1);
    pal_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    free(slash_doc);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    YAMD_CHECK_INT(yamd_i18n_set_language(oldlang), 1);
}

/* TC-CP-108: i18n_zh.inc keys stay strictly byte-sorted with no duplicates,
 * and every non-export command table row has a real yamd_app_command case. */
static int pal_decode_quoted(const char *p, char *out, size_t cap) {
    size_t n = 0;
    if (!p || *p != '"') return 0;
    p++;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p) {
            char e = *p++;
            if (e == 'n') c = '\n';
            else if (e == 't') c = '\t';
            else if (e == 'r') c = '\r';
            else c = e;
        }
        if (n + 1 < cap) out[n++] = c;
    }
    if (*p != '"') return 0;
    out[n] = '\0';
    return 1;
}

static void tc_cp108_i18n_and_app_audit(void) {
    FILE *f;
    char line[2048], prev[1024] = "";
    int has_prev = 0, count = 0, i;
    char *app_src, *body, *end, *hdr, *hp, *hend;
    char enum_names[YAMD_CMD_COUNT][96];
    long size;
    f = fopen(YAMD_TEST_SOURCE_DIR "/src/service/i18n_zh.inc", "rb");
    YAMD_CHECK(f != NULL);
    if (f) {
        while (fgets(line, sizeof line, f)) {
            char key[1024];
            char *p = line;
            while (*p == ' ' || *p == '\t') p++;
            if (*p != '{') continue;
            p++;
            while (*p == ' ' || *p == '\t') p++;
            if (!pal_decode_quoted(p, key, sizeof key)) continue;
            if (has_prev && strcmp(prev, key) >= 0) {
                fprintf(stderr, "i18n out of order: [%s] then [%s]\n", prev, key);
                YAMD_CHECK(0);
            }
            snprintf(prev, sizeof prev, "%s", key);
            has_prev = 1;
            count++;
        }
        fclose(f);
    }
    YAMD_CHECK(count > 500);

    /* Enum symbol per command id, parsed from cmd.h, so the app audit looks
     * for the real `case YAMD_CMD_...:` label rather than the kebab name. */
    memset(enum_names, 0, sizeof enum_names);
    f = fopen(YAMD_TEST_SOURCE_DIR "/src/core/cmd.h", "rb");
    YAMD_CHECK(f != NULL);
    if (f) {
        int idx = 0;
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
        hdr = (char *)malloc((size_t)size + 1);
        YAMD_CHECK(hdr != NULL);
        if (hdr) {
            size_t n = fread(hdr, 1, (size_t)size, f);
            hdr[n] = '\0';
            hp = strstr(hdr, "typedef enum yamd_command");
            hend = hp ? strstr(hp, "} yamd_command") : NULL;
            YAMD_CHECK(hp != NULL && hend != NULL);
            while (hp && hend && hp < hend) {
                if (hp[0] == '/' && hp[1] == '*') {
                    hp = strstr(hp + 2, "*/");
                    if (!hp) break;
                    hp += 2;
                } else if (hp[0] == '/' && hp[1] == '/') {
                    while (*hp && *hp != '\n') hp++;
                } else if (strncmp(hp, "YAMD_CMD_", 9) == 0) {
                    size_t len = 0;
                    while ((hp[len] >= 'A' && hp[len] <= 'Z') ||
                           (hp[len] >= '0' && hp[len] <= '9') || hp[len] == '_')
                        len++;
                    if (idx < (int)YAMD_CMD_COUNT && len < sizeof enum_names[0]) {
                        memcpy(enum_names[idx], hp, len);
                        enum_names[idx][len] = '\0';
                    }
                    idx++;
                    hp += len;
                } else {
                    hp++;
                }
            }
            free(hdr);
        }
        fclose(f);
    }

    f = fopen(YAMD_TEST_SOURCE_DIR "/src/shell/app.c", "rb");
    YAMD_CHECK(f != NULL);
    if (f) {
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
        app_src = (char *)malloc((size_t)size + 1);
        YAMD_CHECK(app_src != NULL);
        if (app_src) {
            size_t n = fread(app_src, 1, (size_t)size, f);
            app_src[n] = '\0';
            body = strstr(app_src, "int yamd_app_command(yamd_app *app,");
            YAMD_CHECK(body != NULL);
            if (body) {
                end = strstr(body, "\n}\n");
                YAMD_CHECK(end != NULL);
                if (end) *end = '\0';
                YAMD_CHECK(strstr(body, "yamd_cmd_export_format(cmd)") != NULL);
                for (i = 0; i < (int)yamd_cmd_table_count; i++) {
                    const yamd_cmd_entry *e = &yamd_cmd_table[i];
                    char needle[128];
                    if (yamd_cmd_export_format(e->id) >= 0) continue;
                    if (!enum_names[e->id][0]) {
                        YAMD_CHECK(0);
                        continue;
                    }
                    snprintf(needle, sizeof needle, "case %s:", enum_names[e->id]);
                    if (!strstr(body, needle)) {
                        fprintf(stderr, "command missing from yamd_app_command: %s\n",
                                enum_names[e->id]);
                        YAMD_CHECK(0);
                    }
                }
            }
            free(app_src);
        }
        fclose(f);
    }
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
    {"TC-CP-101", "命令面板全命令收录（FR-CMD-005）：动态统计除自身外表内全部命令、空查询保持目录顺序、稳定名往返、反向链接命令在表且被收录", 2,
     tc_cp101_collect_all},
    {"TC-CP-102", "命令面板隐藏/上下文命令与可用性（FR-CMD-005）：仅上下文命令可搜、隐藏导出格式菜单禁用而面板可用且可执行、栈上 AVAIL_LATER/选择条件禁用", 2,
     tc_cp102_hidden_context_later},
    {"TC-CP-103", "命令面板禁用态（FR-CMD-005）：只读下编辑命令禁用、方向键跳过灰项、Enter 与真实点击禁用 Bold 无效并保持打开、反向链接仍可执行", 2,
     tc_cp103_disabled_readonly},
    {"TC-CP-104", "命令面板搜索排序（FR-CMD-005）：英文/中文标签、kebab/空格命令名、别名、多词 AND、中文双词、同分稳定顺序", 2,
     tc_cp104_search_ranking},
    {"TC-CP-105", "命令面板动态快捷键标签（FR-CMD-005）：改键后标签实时更新为 Ctrl+Alt+B、解除绑定后不显示", 2,
     tc_cp105_dynamic_shortcut},
    {"TC-CP-106", "命令面板执行闭环与焦点（FR-CMD-005）：Bold 关闭面板并应用、Undo 恢复、下一帧推入文本进入画布", 2,
     tc_cp106_execute_bold_focus},
    {"TC-CP-107", "命令面板跨功能衔接（FR-CMD-005）：执行 Quick Open/Preferences 正常开新模态、执行 Backlinks 切侧栏面板", 2,
     tc_cp107_execute_modal_and_backlinks},
    {"TC-CP-108", "命令面板审计与 i18n（FR-CMD-005）：i18n_zh.inc 严格有序无重复，所有非导出命令在 yamd_app_command 有真实 case", 2,
     tc_cp108_i18n_and_app_audit},
    {"TC-CP-109", "命令面板多光标与撤销栈（FR-CMD-005/FR-CMD-006/FR-WYS-024）：真实快捷键打开与 Esc 保留多选区、面板加粗折叠主选区，斜杆插入与面板代码块命令各自独立撤销", 2,
     tc_cp109_multicursor_shortcut_escape_bold},
};

const yamd_test_suite yamd_suite_palette = {"palette", k_cases,
                                            (int)(sizeof k_cases / sizeof k_cases[0])};
