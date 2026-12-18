"""Mutations for the File > Export menu command (TC-IO-015, TC-WYS-017):
the command row and name, the HTML save picker wiring, the pending export
handling and the HTML export action itself."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

CMD = "src/core/cmd.c"
SH = "src/shell/shell.c"
AP = "src/shell/app.c"
FILES = [CMD, SH, AP]
C1 = "TC-IO-015"
C2 = "TC-WYS-017"

MUTATIONS = [
    # ---- command table and names ----
    ('cmd_export_label', CMD,
     '    { YAMD_CMD_EXPORT, "Export...", NULL, YAMD_CMD_MENU_FILE,\n'
     '      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },',
     '    { YAMD_CMD_EXPORT, "Export", NULL, YAMD_CMD_MENU_FILE,\n'
     '      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },',
     C1, 'the File menu row is labelled Export instead of Export...'),
    ('cmd_export_menu_view', CMD,
     '    { YAMD_CMD_EXPORT, "Export...", NULL, YAMD_CMD_MENU_FILE,\n'
     '      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },',
     '    { YAMD_CMD_EXPORT, "Export...", NULL, YAMD_CMD_MENU_VIEW,\n'
     '      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },',
     C1, 'Export is placed in the View menu instead of File'),
    ('cmd_export_not_in_menu', CMD,
     '    { YAMD_CMD_EXPORT, "Export...", NULL, YAMD_CMD_MENU_FILE,\n'
     '      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },',
     '    { YAMD_CMD_EXPORT, "Export...", NULL, YAMD_CMD_MENU_FILE,\n'
     '      0, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },',
     C1, 'Export is not placed in the menu bar'),
    ('cmd_export_avail_path', CMD,
     '    { YAMD_CMD_EXPORT, "Export...", NULL, YAMD_CMD_MENU_FILE,\n'
     '      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },',
     '    { YAMD_CMD_EXPORT, "Export...", NULL, YAMD_CMD_MENU_FILE,\n'
     '      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_PATH, YAMD_CMD_CHECK_NONE, 0 },',
     C1, 'Export requires a document path instead of always being available'),
    ('cmd_export_name_wrong', CMD,
     '    case YAMD_CMD_EXPORT: return "export";',
     '    case YAMD_CMD_EXPORT: return "export-file";',
     C1, 'the command name is not export'),
    ('cmd_export_modifies', CMD,
     '    case YAMD_CMD_SAVE_AS:\n    case YAMD_CMD_UNDO:',
     '    case YAMD_CMD_SAVE_AS:\n    case YAMD_CMD_EXPORT:\n    case YAMD_CMD_UNDO:',
     C1, 'Export is treated as a modifying command and blocked in read-only mode'),

    # ---- shell save picker ----
    ('sh_export_picker_title', SH,
     '        if (cui_file_picker(ctx, "export-picker", &shell->export_picker_open, picked,\n'
     '                            sizeof picked, .title = "Export HTML", .save = true,',
     '        if (cui_file_picker(ctx, "export-picker", &shell->export_picker_open, picked,\n'
     '                            sizeof picked, .title = "Export", .save = true,',
     C1, 'the picker title is wrong'),
    ('sh_export_picker_id', SH,
     '        if (cui_file_picker(ctx, "export-picker", &shell->export_picker_open, picked,',
     '        if (cui_file_picker(ctx, "export-dialog", &shell->export_picker_open, picked,',
     C1, 'the picker id is wrong'),
    ('sh_export_no_save_flag', SH,
     '                            sizeof picked, .title = "Export HTML", .save = true,',
     '                            sizeof picked, .title = "Export HTML", .save = false,',
     C1, 'the export picker is opened in open mode'),
    ('sh_export_no_confirm', SH,
     '                            .filter = "*.html;*.htm", .filter_label = "HTML",\n'
     '                            .confirm_overwrite = true) &&',
     '                            .filter = "*.html;*.htm", .filter_label = "HTML",\n'
     '                            .confirm_overwrite = false) &&',
     C1, 'the export picker overwrites without asking'),
    ('sh_export_start_null', SH,
     '                            sizeof picked, .title = "Export HTML", .save = true,\n'
     '                            .start = shell->export_picker_start,',
     '                            sizeof picked, .title = "Export HTML", .save = true,\n'
     '                            .start = NULL,',
     C1, 'the export picker ignores the document directory'),
    ('sh_export_path_empty', SH,
     '            snprintf(shell->export_path, sizeof shell->export_path, "%s", picked);\n'
     '            shell->export_pending = 1;',
     '            snprintf(shell->export_path, sizeof shell->export_path, "%s", "");\n'
     '            shell->export_pending = 1;',
     C1, 'the picked export path is discarded'),
    ('sh_export_pending_not_set', SH,
     '            snprintf(shell->export_path, sizeof shell->export_path, "%s", picked);\n'
     '            shell->export_pending = 1;',
     '            snprintf(shell->export_path, sizeof shell->export_path, "%s", picked);\n'
     '            shell->export_pending = 0;',
     C1, 'the picked export path never reaches the app'),

    # ---- app command and pending export ----
    ('app_export_no_picker', AP,
     '        app->shell.export_picker_open = true;\n        return 1;\n    }\n'
     '    case YAMD_CMD_REOPEN_CLOSED: {',
     '        app->shell.export_picker_open = false;\n        return 1;\n    }\n'
     '    case YAMD_CMD_REOPEN_CLOSED: {',
     C1, 'the Export command never opens the picker'),
    ('app_export_modal_guard', AP,
     '        if (app->shell.conflict_open || app->shell.close_prompt_open ||\n'
     '            app->shell.quick_open_open || app->shell.preferences_open ||\n'
     '            app->shell.export_picker_open)\n            return 0;\n        dir[0] = \'\\0\';',
     '        if (app->shell.conflict_open || app->shell.close_prompt_open ||\n'
     '            app->shell.quick_open_open || app->shell.preferences_open ||\n'
     '            app->shell.preferences_open)\n            return 0;\n        dir[0] = \'\\0\';',
     C1, 'Export can be opened a second time while its picker is open'),
    ('app_export_start_dot', AP,
     '        snprintf(app->shell.export_picker_start, sizeof app->shell.export_picker_start, "%s",\n'
     '                 d);',
     '        snprintf(app->shell.export_picker_start, sizeof app->shell.export_picker_start, "%s",\n'
     '                 ".");',
     C1, 'the export picker does not start in the document directory'),
    ('app_export_base_untitled_wrong', AP,
     '        base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled.md";',
     '        base = app->doc.path ? yamd_file_base_name(app->doc.path) : "untitled.md";',
     C1, 'an untitled document suggests a lower-case file name'),
    ('app_export_strip_condition', AP,
     '        if (dot && dot != name) *dot = \'\\0\';\n'
     '        if (strlen(name) + 6 > sizeof name) return 0;',
     '        if (dot && dot == name) *dot = \'\\0\';\n'
     '        if (strlen(name) + 6 > sizeof name) return 0;',
     C1, 'the markdown extension is not stripped from the suggested name'),
    ('app_export_ext_wrong', AP,
     '        strncat(name, ".html", sizeof name - strlen(name) - 1);',
     '        strncat(name, ".htm", sizeof name - strlen(name) - 1);',
     C1, 'the suggested export extension is not .html'),
    ('app_export_size_guard', AP,
     '        if (strlen(name) + 6 > sizeof name) return 0;',
     '        if (strlen(name) + 6 > 0) return 0;',
     C1, 'the export command always refuses to open the picker'),
    ('app_export_pending_path_empty', AP,
     '    if (app->shell.export_pending) {\n'
     '        char path[1024];\n'
     '        snprintf(path, sizeof path, "%s", app->shell.export_path);',
     '    if (app->shell.export_pending) {\n'
     '        char path[1024];\n'
     '        snprintf(path, sizeof path, "%s", "");',
     C1, 'the pending export loses its path'),
    ('app_export_pending_not_cleared', AP,
     '    if (app->shell.export_pending) {\n'
     '        char path[1024];\n'
     '        snprintf(path, sizeof path, "%s", app->shell.export_path);\n'
     '        app->shell.export_pending = 0;',
     '    if (app->shell.export_pending) {\n'
     '        char path[1024];\n'
     '        snprintf(path, sizeof path, "%s", app->shell.export_path);\n'
     '        app->shell.export_pending = 1;',
     C1, 'the pending export flag is never cleared'),
    ('app_export_pending_ignored', AP,
     '        if (path[0]) (void)yamd_app_export_html(app, path);\n    }\n'
     '    if (app->shell.fs_request_pending) {',
     '        if (path[0]) (void)yamd_app_export_html(app, "");\n    }\n'
     '    if (app->shell.fs_request_pending) {',
     C1, 'the pending export never writes the file'),

    # ---- the export action ----
    ('app_export_no_name_msg', AP,
     '    if (!app || !path || !path[0]) {\n'
     '        if (app) snprintf(app->message, sizeof app->message, "no file name given");\n'
     '        return 0;\n'
     '    }\n'
     '    yamd_html_export_options_init(&opts);',
     '    if (!app || !path || !path[0]) {\n'
     '        if (app) snprintf(app->message, sizeof app->message, "missing export path");\n'
     '        return 0;\n'
     '    }\n'
     '    yamd_html_export_options_init(&opts);',
     C1, 'the missing-path error message is wrong'),
    ('app_export_title_base_wrong', AP,
     '    yamd_html_export_options_init(&opts);\n'
     '    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled";',
     '    yamd_html_export_options_init(&opts);\n'
     '    base = "Document";',
     C1, 'the exported HTML title ignores the document name'),
    ('app_export_title_strip', AP,
     '    dot = strrchr(title, \'.\');\n'
     '    if (dot && dot != title) *dot = \'\\0\';\n'
     '    opts.title = title;',
     '    dot = strrchr(title, \'.\');\n'
     '    if (dot && dot == title) *dot = \'\\0\';\n'
     '    opts.title = title;',
     C1, 'the exported HTML title keeps the .md extension'),
    ('app_export_opts_title', AP,
     '    opts.title = title;',
     '    opts.title = NULL;',
     C1, 'the export options do not receive the document title'),
    ('app_export_len_zero', AP,
     '    if (!yamd_export_html_file(text ? text : "", text ? app->doc.len : 0, &opts, path, err,\n'
     '                               sizeof err)) {',
     '    if (!yamd_export_html_file(text ? text : "", 0, &opts, path, err,\n'
     '                               sizeof err)) {',
     C1, 'the exported HTML is given an empty document'),
    ('app_export_error_msg', AP,
     '    if (!yamd_export_html_file(text ? text : "", text ? app->doc.len : 0, &opts, path, err,\n'
     '                               sizeof err)) {\n'
     '        snprintf(app->message, sizeof app->message, "%s", err);',
     '    if (!yamd_export_html_file(text ? text : "", text ? app->doc.len : 0, &opts, path, err,\n'
     '                               sizeof err)) {\n'
     '        app->message[0] = \'\\0\';',
     C1, 'a failed export reports no error message'),
    ('app_export_success_msg', AP,
     '    snprintf(app->message, sizeof app->message, "Exported %s", yamd_file_base_name(path));',
     '    snprintf(app->message, sizeof app->message, "Exported");',
     C1, 'the success message omits the exported file name'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
