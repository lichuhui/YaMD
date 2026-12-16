"""Mutations for the file picker extras (All files toggle, overwrite confirm),
New / New tab semantics (TC-FILE-022, TC-FILE-023, TC-WYS-017)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FILES_C = "third_party/cui/src/cui_files.c"
SHELL = "src/shell/shell.c"
CMD = "src/core/cmd.c"
APP = "src/shell/app.c"
FILES = [FILES_C, SHELL, CMD, APP]

MUTATIONS = [
    (
        "all_files_filter_not_dropped",
        FILES_C,
        "        bo.filter = (o->all_files_toggle && s->all) ? NULL : o->filter;\n",
        "        bo.filter = o->filter;\n",
        "TC-FILE-022",
        "the All files checkbox does not drop the Markdown filter",
    ),
    (
        "all_files_checkbox_dead",
        FILES_C,
        "            if (cui_checkbox_ex(ui, \"All files\", &all, NULL)) s->all = all;\n",
        "            if (cui_checkbox_ex(ui, \"All files\", &all, NULL)) { }\n",
        "TC-FILE-022",
        "checking All files does not record the choice",
    ),
    (
        "open_picker_no_all_toggle",
        SHELL,
        "                            .filter_label = \"Markdown\", .all_files_toggle = true) &&\n",
        "                            .filter_label = \"Markdown\") &&\n",
        "TC-FILE-022",
        "the Open picker shows no All files checkbox",
    ),
    (
        "save_picker_no_confirm",
        SHELL,
        "                            .filter_label = \"Markdown\", .confirm_overwrite = true) &&\n",
        "                            .filter_label = \"Markdown\") &&\n",
        "TC-FILE-022",
        "the Save As picker overwrites without asking",
    ),
    (
        "overwrite_never_arms",
        FILES_C,
        "                if (target_exists && !armed) {\n",
        "                if (target_exists && !armed && s->name[0] == '\\0') {\n",
        "TC-FILE-022",
        "the first Save press writes over an existing file at once",
    ),
    (
        "overwrite_never_completes",
        FILES_C,
        "                if (target_exists && !armed) {\n",
        "                if (target_exists) {\n",
        "TC-FILE-022",
        "Replace keeps asking and never overwrites",
    ),
    (
        "overwrite_exists_not_checked",
        FILES_C,
        "                    target_exists = cui__fp_exists(save_target);\n",
        "                    target_exists = false;\n",
        "TC-FILE-022",
        "an existing target is not detected",
    ),
    (
        "new_shortcut_missing",
        CMD,
        "    { YAMD_CMD_NEW, \"New\", \"Ctrl+N\", YAMD_CMD_MENU_FILE,\n",
        "    { YAMD_CMD_NEW, \"New\", NULL, YAMD_CMD_MENU_FILE,\n",
        "TC-FILE-023",
        "the New row drops its Ctrl+N label",
    ),
    (
        "new_tab_shortcut_wrong",
        SHELL,
        "    { CUI_MOD_PRIMARY | CUI_MOD_ALT, CUI_KEY_T, YAMD_CMD_NEW_TAB },\n",
        "    { CUI_MOD_PRIMARY | CUI_MOD_ALT, CUI_KEY_T, YAMD_CMD_NEW },\n",
        "TC-FILE-023",
        "Ctrl+Alt+T maps to New instead of New tab",
    ),
    (
        "new_discards_active_doc",
        APP,
        "    case YAMD_CMD_NEW:\n"
        "    case YAMD_CMD_NEW_TAB:\n"
        "        /* A fresh untitled tab beside the open ones (docs/03 §3.3: New and\n"
        "         * New tab; closing tabs asks about unsaved changes, creating one never\n"
        "         * discards another). */\n"
        "        return yamd_app_open(app, NULL);\n",
        "    case YAMD_CMD_NEW:\n"
        "        if (cmd == YAMD_CMD_NEW) return yamd_doc_set_text(&app->doc, \"\", 0);\n"
        "        return yamd_app_open(app, NULL);\n"
        "    case YAMD_CMD_NEW_TAB:\n"
        "        return yamd_app_open(app, NULL);\n",
        "TC-FILE-023",
        "New wipes the active document instead of opening a tab",
    ),
    (
        "new_tab_marked_later",
        CMD,
        "    { YAMD_CMD_NEW_TAB, \"New tab\", \"Ctrl+Alt+T\", YAMD_CMD_MENU_FILE,\n"
        "      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },\n",
        "    { YAMD_CMD_NEW_TAB, \"New tab\", \"Ctrl+Alt+T\", YAMD_CMD_MENU_FILE,\n"
        "      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_LATER, YAMD_CMD_CHECK_NONE, 0 },\n",
        "TC-WYS-017",
        "New tab is disabled in the menu",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
