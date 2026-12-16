"""Mutations for quick open, command-line startup and read-only mode
(TC-FILE-014 / TC-FILE-015 / TC-FILE-016).

Each mutation breaks one property the cases pin down: the fuzzy scorer, the
quick-open dialog's command/filter/selection/open paths, the CLI flags and app
start modes, read-only detection and the command/menu/input/toggle guards.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

WS = "src/service/workspace.c"
FILE = "src/service/file.c"
CLI = "src/app/cli.c"
APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
CMD = "src/core/cmd.c"
FILES = [WS, FILE, CLI, APP, SHELL, CMD]

MUTATIONS = [
    (
        "fuzzy_case_sensitive",
        WS,
        "        if (ascii_lower((unsigned char)text[i]) != ascii_lower((unsigned char)query[qi]))\n"
        "            continue;\n",
        "        if (ascii_lower((unsigned char)text[i]) != (unsigned char)query[qi])\n"
        "            continue;\n",
        "TC-FILE-014",
        "fuzzy matching stops folding the query to lower case",
    ),
    (
        "fuzzy_empty_rejects",
        WS,
        "    if (qlen == 0) return 0;\n",
        "    if (qlen == 0) return -1;\n",
        "TC-FILE-014",
        "an empty quick-open query matches no files",
    ),
    (
        "quick_open_unwired",
        APP,
        "        app->shell.quick_open_open = true;\n",
        "        app->shell.quick_open_open = false;\n",
        "TC-FILE-014",
        "the Quick open command never opens the dialog",
    ),
    (
        "quick_open_no_filter",
        SHELL,
        "        int sc = yamd_workspace_fuzzy_score(shell->quick_open_query, qi->items[i].rel);\n",
        "        int sc = 0;\n",
        "TC-FILE-014",
        "the quick-open list ignores the query",
    ),
    (
        "quick_open_down_ignored",
        SHELL,
        "    if (cui_key_pressed(ctx, CUI_KEY_DOWN) && shell->quick_open_match_count > 0) {\n",
        "    if (cui_key_pressed(ctx, CUI_KEY_DOWN) && shell->quick_open_match_count > 9999) {\n",
        "TC-FILE-014",
        "Down does not move the quick-open selection",
    ),
    (
        "quick_open_enter_drops",
        SHELL,
        "    if ((input_flags & CUI_SUBMITTED) && shell->quick_open_match_count > 0 &&\n"
        "        shell->quick_index) {\n",
        "    if ((input_flags & CUI_FOCUSED) && shell->quick_open_match_count > 0 &&\n"
        "        shell->quick_index) {\n",
        "TC-FILE-014",
        "the submit flag does not open the selected quick-open result",
    ),
    (
        "cli_new_ignored",
        CLI,
        "        if (strcmp(a, \"--new\") == 0) {\n"
        "            cli.new_file = 1;\n",
        "        if (strcmp(a, \"--new\") == 0) {\n"
        "            cli.new_file = 0;\n",
        "TC-CLI-009",
        "--new is parsed but not recorded",
    ),
    (
        "app_new_restores_session",
        APP,
        "    if (mode == YAMD_START_NEW) {\n",
        "    if (mode == (yamd_start_mode)99) {\n",
        "TC-FILE-015",
        "starting with --new restores the saved session instead",
    ),
    (
        "reopen_recovers_draft",
        APP,
        "    if (mode != YAMD_START_REOPEN && app_try_recover(app, path))\n",
        "    if (app_try_recover(app, path))\n",
        "TC-FILE-015",
        "--reopen-file still applies the recovery snapshot",
    ),
    (
        "missing_path_not_created",
        APP,
        "        if (yamd_doc_set_path(&app->doc, path)) {\n"
        "            app->doc.file_readonly = 0;\n"
        "            app->doc.readonly_user = 0;\n",
        "        if (yamd_doc_set_path(&app->doc, NULL)) {\n"
        "            app->doc.file_readonly = 0;\n"
        "            app->doc.readonly_user = 0;\n",
        "TC-FILE-015",
        "a missing path fails to keep the new document's path",
    ),
    (
        "same_path_strcmp",
        APP,
        "            if (d && d->path && app_same_path(d->path, path))\n",
        "            if (d && d->path && strcmp(d->path, path) == 0)\n",
        "TC-FILE-014",
        "opening de-duplication compares paths byte for byte across separator styles",
    ),
    (
        "readonly_not_detected",
        FILE,
        "    read_only = yamd_file_path_readonly(path);\n",
        "    read_only = 0;\n",
        "TC-FILE-016",
        "opening a read-only file does not enter read-only mode",
    ),
    (
        "menu_ignores_readonly",
        SHELL,
        "    if (yamd_doc_readonly(doc) && yamd_cmd_modifies(entry->id)) return 1;\n",
        "    if (yamd_doc_readonly(doc) && yamd_cmd_modifies(entry->id) &&\n"
        "        entry->avail == YAMD_CMD_AVAIL_LATER)\n"
        "        return 1;\n",
        "TC-FILE-016",
        "the menu leaves edit commands enabled in read-only mode",
    ),
    (
        "save_not_modifying",
        CMD,
        "    case YAMD_CMD_SAVE:\n"
        "    case YAMD_CMD_UNDO:\n",
        "    case YAMD_CMD_UNDO:\n",
        "TC-FILE-016",
        "Save is no longer treated as a modifying command in read-only mode",
    ),
    (
        "command_readonly_bypass",
        APP,
        "    if (yamd_doc_readonly(&app->doc) && yamd_cmd_modifies(cmd)) {\n",
        "    if (yamd_doc_readonly(&app->doc) && yamd_cmd_modifies(cmd) &&\n"
        "        cmd == YAMD_CMD_NONE) {\n",
        "TC-FILE-016",
        "the command layer runs edit commands on a read-only document",
    ),
    (
        "readonly_text_allowed",
        APP,
        "    case YAMD_UI_EVENT_TEXT:\n"
        "        if (yamd_doc_readonly(&app->doc)) return 1;\n",
        "    case YAMD_UI_EVENT_TEXT:\n"
        "        if (yamd_doc_readonly(&app->doc) && app->doc.len == (size_t)-1) return 1;\n",
        "TC-FILE-016",
        "typed text reaches a read-only document",
    ),
    (
        "readonly_blocks_navigation",
        APP,
        "            if (!nav) return 1;\n",
        "            if (!nav || ev->key == YAMD_UI_KEY_RIGHT) return 1;\n",
        "TC-FILE-016",
        "read-only mode blocks caret navigation as well as edits",
    ),
    (
        "readonly_toggle_stuck_on",
        APP,
        "        app->doc.readonly_user = !app->doc.readonly_user;\n",
        "        app->doc.readonly_user = 1;\n",
        "TC-FILE-016",
        "read-only mode cannot be turned off again on a writable document",
    ),
    (
        "readonly_file_toggle_left",
        APP,
        "        if (app->doc.file_readonly && !app->doc.readonly_user) {\n",
        "        if (app->doc.file_readonly == 2 && !app->doc.readonly_user) {\n",
        "TC-FILE-016",
        "Ctrl+Alt+R reports success while the file itself is read-only",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
