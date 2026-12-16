"""Mutations for the Open/Save As dialogs and Reopen closed tab
(TC-FILE-018 / TC-FILE-019, plus the read-only Save As check)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FILE = "src/service/file.c"
APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
CMD = "src/core/cmd.c"
FILES = [FILE, APP, SHELL, CMD]

MUTATIONS = [
    (
        "save_as_writes_old_path",
        FILE,
        "    if (write_atomic(copy, payload, payload_len, err, err_cap)) {\n",
        "    if (write_atomic(doc->path ? doc->path : copy, payload, payload_len, err, err_cap)) {\n",
        "TC-FILE-018",
        "Save As writes back to the old path instead of the chosen one",
    ),
    (
        "save_as_keeps_path",
        FILE,
        "        if (yamd_doc_set_path(doc, copy)) {\n",
        "        if (yamd_doc_set_path(doc, NULL)) {\n",
        "TC-FILE-018",
        "Save As does not move the document to the new path",
    ),
    (
        "save_as_stays_modified",
        FILE,
        "            identity_record(&doc->identity, payload, payload_len, mtime, have_mtime);\n"
        "            doc->modified = 0;\n",
        "            identity_record(&doc->identity, payload, payload_len, mtime, have_mtime);\n"
        "            doc->modified = 1;\n",
        "TC-FILE-018",
        "Save As leaves the document marked modified",
    ),
    (
        "open_command_no_picker",
        APP,
        "            app->shell.open_picker_open = true;\n",
        "            app->shell.open_picker_open = false;\n",
        "TC-FILE-018",
        "the Open command never opens the file picker",
    ),
    (
        "saveas_command_no_picker",
        APP,
        "            app->shell.save_as_picker_open = true;\n",
        "            app->shell.save_as_picker_open = false;\n",
        "TC-FILE-018",
        "the Save As command never opens the file picker",
    ),
    (
        "open_start_dir_dot",
        APP,
        "            snprintf(app->shell.open_picker_start, sizeof app->shell.open_picker_start,\n"
        "                     \"%s\", d);\n",
        "            snprintf(app->shell.open_picker_start, sizeof app->shell.open_picker_start,\n"
        "                     \"%s\", \".\");\n",
        "TC-FILE-018",
        "Open starts in the process folder instead of the document's folder",
    ),
    (
        "saveas_name_untitled",
        APP,
        "            snprintf(app->shell.save_as_picker_name,\n"
        "                     sizeof app->shell.save_as_picker_name, \"%s\", name);\n",
        "            snprintf(app->shell.save_as_picker_name,\n"
        "                     sizeof app->shell.save_as_picker_name, \"%s\",\n"
        "                     name[0] ? \"default.md\" : name);\n",
        "TC-FILE-018",
        "Save As does not start with the current file name",
    ),
    (
        "open_picker_drop_result",
        SHELL,
        "            snprintf(shell->file_open_path, sizeof shell->file_open_path, \"%s\", picked);\n"
        "            shell->file_open_offset = 0;\n"
        "            shell->file_open_has_offset = 0;\n"
        "            shell->file_open_pending = 1;\n",
        "            snprintf(shell->file_open_path, sizeof shell->file_open_path, \"%s\", picked);\n"
        "            shell->file_open_offset = 0;\n"
        "            shell->file_open_has_offset = 0;\n"
        "            shell->file_open_pending = 0;\n",
        "TC-FILE-018",
        "the Open picker result is not forwarded to the app",
    ),
    (
        "save_as_drop_result",
        SHELL,
        "            snprintf(shell->save_as_path, sizeof shell->save_as_path, \"%s\", picked);\n"
        "            shell->save_as_pending = 1;\n",
        "            snprintf(shell->save_as_path, sizeof shell->save_as_path, \"%s\", picked);\n"
        "            shell->save_as_pending = 0;\n",
        "TC-FILE-018",
        "the Save As picker result is not forwarded to the app",
    ),
    (
        "app_save_as_drain_skipped",
        APP,
        "    if (app->shell.save_as_pending) {\n"
        "        char path[1024];\n",
        "    if (app->shell.save_as_pending && app->shell.save_as_path[0] == '\\0') {\n"
        "        char path[1024];\n",
        "TC-FILE-018",
        "the app ignores a pending Save As path",
    ),
    (
        "closed_record_inactive_dropped",
        APP,
        "    if (t->doc.path && t->doc.path[0]) app_record_closed(app, t->doc.path);\n",
        "    if (t->doc.path && t->doc.path[0] && t->doc.len == (size_t)-1)\n"
        "        app_record_closed(app, t->doc.path);\n",
        "TC-FILE-019",
        "closing a background tab does not remember its path",
    ),
    (
        "closed_record_last_dropped",
        APP,
        "        if (app->doc.path && app->doc.path[0]) app_record_closed(app, app->doc.path);\n",
        "        if (app->doc.path && app->doc.path[0] && app->doc.len == (size_t)-1)\n"
        "            app_record_closed(app, app->doc.path);\n",
        "TC-FILE-019",
        "closing the last tab does not remember its path",
    ),
    (
        "reopen_lifo_wrong",
        APP,
        "        snprintf(path, sizeof path, \"%s\", app->closed_paths[app->closed_count - 1]);\n"
        "        app->closed_count--;\n",
        "        snprintf(path, sizeof path, \"%s\", app->closed_paths[0]);\n"
        "        app->closed_count--;\n",
        "TC-FILE-019",
        "Reopen takes the oldest closed path instead of the newest",
    ),
    (
        "reopen_count_not_decremented",
        APP,
        "        app->closed_count--;\n"
        "        if (!yamd_app_open(app, path)) {\n",
        "        /* mutated: the closed entry is not consumed */\n"
        "        if (!yamd_app_open(app, path)) {\n",
        "TC-FILE-019",
        "reopening a closed tab leaves it on the stack",
    ),
    (
        "shortcut_open_wrong",
        SHELL,
        "    { CUI_MOD_PRIMARY, CUI_KEY_O, YAMD_CMD_OPEN },\n",
        "    { CUI_MOD_PRIMARY, CUI_KEY_O, YAMD_CMD_SAVE_AS },\n",
        "TC-FILE-018",
        "Ctrl+O maps to the wrong command",
    ),
    (
        "shortcut_saveas_wrong",
        SHELL,
        "    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_S, YAMD_CMD_SAVE_AS },\n",
        "    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_S, YAMD_CMD_SAVE },\n",
        "TC-FILE-018",
        "Ctrl+Shift+S maps to Save instead of Save As",
    ),
    (
        "shortcut_reopen_wrong",
        SHELL,
        "    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_T, YAMD_CMD_REOPEN_CLOSED },\n",
        "    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_T, YAMD_CMD_SIDEBAR_TREE },\n",
        "TC-FILE-019",
        "Ctrl+Shift+T maps to the wrong command",
    ),
    (
        "save_as_not_modifying",
        CMD,
        "    case YAMD_CMD_SAVE:\n"
        "    case YAMD_CMD_SAVE_AS:\n"
        "    case YAMD_CMD_UNDO:\n",
        "    case YAMD_CMD_SAVE:\n"
        "    case YAMD_CMD_UNDO:\n",
        "TC-FILE-016",
        "Save As is no longer disabled in read-only mode",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
