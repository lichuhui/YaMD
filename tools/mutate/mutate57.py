"""Mutations for the file tree operations (FR-FILE-012, TC-FILE-021)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FILEOPS = "src/service/fileops.c"
APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
FILES = [FILEOPS, APP, SHELL]

MUTATIONS = [
    (
        "name_accepts_separator",
        FILEOPS,
        "        if (c < 32 || is_sep((char)c)) {\n",
        "        if (c < 32) {\n",
        "TC-FILE-021",
        "names containing a path separator are accepted",
    ),
    (
        "name_accepts_dotdot",
        FILEOPS,
        "    if (strcmp(name, \".\") == 0 || strcmp(name, \"..\") == 0) {\n",
        "    if (strcmp(name, \".\") == 0) {\n",
        "TC-FILE-021",
        "\"..\" passes the name check",
    ),
    (
        "rename_does_not_move",
        FILEOPS,
        "    if (!yamd_fileop_move(path, to, err, err_cap)) return 0;\n"
        "    if (out && out_cap) snprintf(out, out_cap, \"%s\", to);\n",
        "    (void)to;\n"
        "    if (out && out_cap) snprintf(out, out_cap, \"%s\", to);\n",
        "TC-FILE-021",
        "rename reports success without moving the file",
    ),
    (
        "duplicate_numbered_name_wrong",
        FILEOPS,
        "            written = snprintf(out, cap, \"%.*s%.*s (copy %d)%s\", (int)dir_len, path,\n"
        "                               (int)stem_len, base, n, dot ? dot : \"\");\n",
        "            written = snprintf(out, cap, \"%.*s%.*s (copy%d)%s\", (int)dir_len, path,\n"
        "                               (int)stem_len, base, n, dot ? dot : \"\");\n",
        "TC-FILE-021",
        "the second copy name loses its space",
    ),
    (
        "duplicate_folder_skips_children",
        FILEOPS,
        "        if (path_is_dir(from)) ok = copy_tree(from, to, depth + 1, err, cap);\n",
        "        if (path_is_dir(from)) ok = 1;\n",
        "TC-FILE-021",
        "duplicating a folder skips its subfolders",
    ),
    (
        "trash_collision_name_wrong",
        FILEOPS,
        "        else snprintf(numbered, sizeof numbered, \"%s.%d\", base, n);\n",
        "        else snprintf(numbered, sizeof numbered, \"%s-%d\", base, n);\n",
        "TC-FILE-021",
        "a second trashed entry gets the wrong collision name",
    ),
    (
        "trash_does_not_move",
        FILEOPS,
        "        if (path_exists(to)) continue;\n"
        "        if (!yamd_fileop_move(path, to, err, err_cap)) return 0;\n",
        "        if (path_exists(to)) continue;\n"
        "        (void)path;\n",
        "TC-FILE-021",
        "Move to Trash reports success without moving the file",
    ),
    (
        "remove_folder_not_recursive",
        FILEOPS,
        "        if (path_is_dir(child)) ok = remove_tree(child, depth + 1, err, cap);\n",
        "        if (path_is_dir(child)) ok = 1;\n",
        "TC-FILE-021",
        "removing a folder leaves its subfolders in place",
    ),
    (
        "trash_dir_wrong_name",
        FILEOPS,
        "    memcpy(out + n, \"/trash\", 7);\n",
        "    memcpy(out + n, \"/trsh\", 6);\n",
        "TC-FILE-021",
        "the trash directory is derived with the wrong name",
    ),
    (
        "undo_create_keeps_entry",
        APP,
        "        ok = yamd_fileop_remove(app->fs_undo.to, err, sizeof err);\n",
        "        ok = 1;\n",
        "TC-FILE-021",
        "undoing a create leaves the entry on disk",
    ),
    (
        "undo_keeps_record",
        APP,
        "    app->fs_undo.valid = 0;\n"
        "    app_workspace_after_op(app);\n",
        "    app->fs_undo.valid = 1;\n"
        "    app_workspace_after_op(app);\n",
        "TC-FILE-021",
        "a second undo repeats the already-undone operation",
    ),
    (
        "rename_does_not_update_open_doc",
        APP,
        "        if (!doc->path || !app_same_path(doc->path, from)) continue;\n",
        "        if (doc->path || !app_same_path(doc->path, from)) continue;\n",
        "TC-FILE-021",
        "an open document keeps the old path after its file is renamed",
    ),
    (
        "trash_not_undoable",
        APP,
        "        ok = yamd_fileop_trash(path, app->trash_dir, out, sizeof out, err, sizeof err);\n"
        "        if (ok) {\n"
        "            app->fs_undo.valid = 1;\n",
        "        ok = yamd_fileop_trash(path, app->trash_dir, out, sizeof out, err, sizeof err);\n"
        "        if (ok) {\n"
        "            app->fs_undo.valid = 0;\n",
        "TC-FILE-021",
        "Move to Trash cannot be undone",
    ),
    (
        "copy_path_skips_clipboard",
        APP,
        "        yamd_ui_clipboard_set(app->ui, path);\n"
        "        app_select_file(app, path);\n",
        "        app_select_file(app, path);\n",
        "TC-FILE-021",
        "Copy path does not write the path to the clipboard",
    ),
    (
        "reveal_passes_empty_path",
        APP,
        "        ok = app->reveal_fn(app->reveal_user, p, err, sizeof err);\n",
        "        ok = app->reveal_fn(app->reveal_user, \"\", err, sizeof err);\n",
        "TC-FILE-021",
        "Reveal hands the launcher an empty path",
    ),
    (
        "new_window_drops_path",
        APP,
        "        ok = app->window_spawn(app->window_spawn_user, p, err, sizeof err);\n",
        "        ok = app->window_spawn(app->window_spawn_user, NULL, err, sizeof err);\n",
        "TC-FILE-021",
        "Open in new window forgets which file to open",
    ),
    (
        "window_mode_ignores_path",
        APP,
        "        if (path && path[0]) {\n"
        "            if (yamd_file_open(&app->doc, path, err, sizeof err)) {\n",
        "        if (path && path[0] && app->tab_count == 0) {\n"
        "            if (yamd_file_open(&app->doc, path, err, sizeof err)) {\n",
        "TC-FILE-021",
        "--new-window with a file starts untitled instead of opening it",
    ),
    (
        "new_file_button_dead",
        SHELL,
        "    if (cui_button_ex(ctx, \"New file\", NULL))\n"
        "        fs_prompt_open_for(shell, ws, doc, YAMD_FSOP_NEW_FILE);\n",
        "    if (cui_button_ex(ctx, \"New file\", NULL)) (void)ws;\n",
        "TC-FILE-021",
        "the New file button opens no prompt",
    ),
    (
        "menu_undo_dead",
        SHELL,
        "        if (cui_menu_item_ex(ctx, \"Undo last file operation\", NULL))\n"
        "            fs_request_set(shell, YAMD_FSOP_UNDO, \"\", \"\");\n",
        "        if (cui_menu_item_ex(ctx, \"Undo last file operation\", NULL)) (void)shell;\n",
        "TC-FILE-021",
        "the Actions menu Undo item sends no request",
    ),
    (
        "prompt_escape_keeps_open",
        SHELL,
        "    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE) && shell->fs_prompt_open)\n"
        "        shell->fs_prompt_open = false;\n",
        "    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE) && shell->fs_prompt_open)\n"
        "        shell->fs_prompt_open = true;\n",
        "TC-FILE-021",
        "Esc does not close the name prompt",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
