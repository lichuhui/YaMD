"""Mutations for the M6 upload limitations round (TC-IMG-110/111): command
line %s formatting and quoting, preview sharing the formatter, URL extraction
from logged output, test-result dialog open/close/text, Save closing the
settings dialog, cancellation reaching the child process and timeout kill."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

PR = "src/service/process.c"
AP = "src/shell/app.c"
SH = "src/shell/shell.c"
FILES = [PR, AP, SH]

MUTATIONS = [
    ('format_append_missing',
     PR,
     '    if (!substituted && argument && argument[0]) {\n',
     '    if (substituted && argument && argument[0]) {\n',
     'TC-IMG-111',
     'a command without %s no longer gets the path appended'),
    ('format_placeholder_not_replaced',
     PR,
     "        if (p[0] == '%' && p[1] == 's') {\n",
     "        if (p[0] == '%' && p[1] == 'x') {\n",
     'TC-IMG-111',
     'a %s placeholder is left in the command line'),
    ('format_second_placeholder_broken',
     PR,
     '            substituted = 1;\n            p += 2;\n',
     '            substituted = 1;\n            p += 1;\n',
     'TC-IMG-111',
     'the character after a replaced %s is copied into the command line'),
    ('format_truncation_accepted',
     PR,
     '    if (*used + n + 1 > cap) return 0;\n',
     '    if (*used + n + 1 > cap) return 1;\n',
     'TC-IMG-111',
     'an overlong command line is reported as formatted'),
    ('preview_ignores_formatter',
     AP,
     '    if (!yamd_process_format_command(app->settings.image_upload_command,\n                                      path && path[0] ? path : NULL, out, cap))\n',
     '    if (app->settings_path[0] != \'\\0\' || !yamd_process_format_command(app->settings.image_upload_command,\n                                      path && path[0] ? path : NULL, out, cap))\n',
     'TC-IMG-111',
     'the first-run preview shows the raw %s placeholder instead of the formatted command'),
    ('upload_output_url_not_extracted',
     AP,
     '    http = strstr(s, "https://");\n',
     '    http = NULL;\n',
     'TC-IMG-110',
     'a banner before the uploaded URL is kept as part of the address'),
    ('result_success_dialog_not_opened',
     AP,
     '        app->shell.upload_result_open = true;\n        app->shell.upload_result_ok = 1;\n',
     '        app->shell.upload_result_open = false;\n        app->shell.upload_result_ok = 1;\n',
     'TC-IMG-110',
     'a successful Test upload does not show its result dialog'),
    ('result_failure_dialog_not_opened',
     AP,
     '            app->shell.upload_result_open = true;\n            app->shell.upload_result_ok = 0;\n',
     '            app->shell.upload_result_open = false;\n            app->shell.upload_result_ok = 0;\n',
     'TC-IMG-110',
     'a failed Test upload does not show its result dialog'),
    ('result_success_text_drops_url',
     AP,
     '        snprintf(app->shell.upload_result_text, sizeof app->shell.upload_result_text,\n                 "Upload succeeded:\\n%s", job->urls[0]);\n',
     '        snprintf(app->shell.upload_result_text, sizeof app->shell.upload_result_text,\n                 "Upload succeeded:\\n%s", "");\n',
     'TC-IMG-110',
     'the result dialog omits the returned address'),
    ('result_close_keeps_dialog_open',
     SH,
     '    if (cui_button_ex(ctx, "Close", &cb)) shell->upload_result_open = false;\n',
     '    if (cui_button_ex(ctx, "Close", &cb)) shell->upload_result_open = true;\n',
     'TC-IMG-110',
     'closing the Test Upload Result dialog leaves it open'),
    ('save_keeps_settings_dialog_open',
     SH,
     '        shell_capture_upload_settings(shell, YAMD_IMAGE_OP_SAVE_UPLOAD);\n        shell->upload_settings_open = false;\n',
     '        shell_capture_upload_settings(shell, YAMD_IMAGE_OP_SAVE_UPLOAD);\n        shell->upload_settings_open = true;\n',
     'TC-IMG-110',
     'Save leaves the upload settings dialog open'),
    ('result_modal_guard_removed',
     AP,
     '            app->shell.image_ops_folder_picker_open || app->shell.upload_settings_open ||\n            app->shell.upload_result_open)\n            return 0;\n        root[0] = \'\\0\';\n',
     '            app->shell.image_ops_folder_picker_open || app->shell.upload_settings_open ||\n            (app->shell.upload_result_open && app == NULL))\n            return 0;\n        root[0] = \'\\0\';\n',
     'TC-IMG-110',
     'Image Operations opens behind the Test Upload Result dialog'),
    ('runner_cancel_not_passed',
     AP,
     '    return yamd_process_capture_ex(command, path, out, out_cap, err, err_cap, 30000,\n                                   app_upload_cancel_check, user);\n',
     '    return yamd_process_capture_ex(command, path, out, out_cap, err, err_cap, 30000,\n                                   app_upload_cancel_check, user ? NULL : NULL);\n',
     'TC-IMG-111',
     'the default upload runner never passes the job cancel flag to the child process'),
    ('process_cancel_check_disabled',
     PR,
     '        if (cancelled && cancelled(cancel_user)) {\n            TerminateProcess(pi.hProcess, 1);\n',
     '        if (cancelled && cancelled(cancel_user) && cancel_user == NULL) {\n            TerminateProcess(pi.hProcess, 1);\n',
     'TC-IMG-111',
     'the Windows capture loop ignores cancellation'),
    ('process_timeout_disabled',
     PR,
     '            if (timeout_ms > 0 && now - start_tick >= (DWORD)timeout_ms) {\n',
     '            if (timeout_ms < 0 && now - start_tick >= (DWORD)timeout_ms) {\n',
     'TC-IMG-111',
     'the Windows capture loop never times out a slow command'),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
