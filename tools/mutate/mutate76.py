"""Mutations for the iPic URL-scheme bridge round (TC-IMG-112): percent
encoding, launch URL/callback, callback URL decoding, timeout/cancel/error
paths, iPic preset metadata/dispatch/config and UI command disabling."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

IP = "src/service/ipic.c"
ST = "src/service/settings.c"
AP = "src/shell/app.c"
SH = "src/shell/shell.c"
FILES = [IP, ST, AP, SH]

MUTATIONS = [
    ('ipic_encode_leaves_space',
     IP,
     '        if (keep) {\n            if (used + 1 >= cap) return 0;\n',
     "        if (keep || c == ' ') {\n            if (used + 1 >= cap) return 0;\n",
     'TC-IMG-112',
     'a space in the iPic filePath is left raw'),
    ('ipic_build_url_bad_callback',
     IP,
     '    n = snprintf(out, cap, "iPic:///upload?filePath=%s&callback=%s", encoded,\n',
     '    n = snprintf(out, cap, "iPic:///upload?filePath=%s&callback=x%s", encoded,\n',
     'TC-IMG-112',
     'the launch URL prefixes the callback parameter'),
    ('ipic_extract_url_requires_boundary',
     IP,
     "        if (p[0] == 'u' && p[1] == 'r' && p[2] == 'l' && p[3] == '=' &&\n",
     "        if (p[0] == 'u' && p[1] == 'r' && p[2] == 'l' && p[3] == ':' &&\n",
     'TC-IMG-112',
     'the callback url parameter is not recognized'),
    ('ipic_extract_no_percent_decode',
     IP,
     '                if (c == \'%\' && q + 2 < line_end) {\n',
     '                if (c == \'%\' && q + 2 < line_end && q[1] == \'%\') {\n',
     'TC-IMG-112',
     'a percent-encoded callback URL is returned still encoded'),
    ('ipic_missing_url_message',
     IP,
     '        if (err && err_cap) snprintf(err, err_cap, "iPic did not return an image address");\n',
     '        if (err && err_cap) snprintf(err, err_cap, "iPic returned no url");\n',
     'TC-IMG-112',
     'a callback without url reports the wrong error'),
    ('ipic_wait_timeout_message',
     IP,
     '        if (deadline && ipic_now_ms() >= deadline) {\n            if (err && err_cap) snprintf(err, err_cap, "iPic upload timed out");\n            goto done;\n        }\n    }\n    ipic_close(server);\n',
     '        if (deadline && ipic_now_ms() >= deadline) {\n            if (err && err_cap) snprintf(err, err_cap, "iPic upload cancelled");\n            goto done;\n        }\n    }\n    ipic_close(server);\n',
     'TC-IMG-112',
     'the wait timeout reports a cancellation'),
    ('ipic_accept_cancel_disabled',
     IP,
     '        if (cancelled && cancelled(cancel_user)) {\n            if (err && err_cap) snprintf(err, err_cap, "iPic upload cancelled");\n            goto done;\n        }\n        if (ipic_wait_readable(server, 20)) {\n',
     '        if (cancelled && cancelled(cancel_user) && cancel_user == NULL) {\n            if (err && err_cap) snprintf(err, err_cap, "iPic upload cancelled");\n            goto done;\n        }\n        if (ipic_wait_readable(server, 20)) {\n',
     'TC-IMG-112',
     'the iPic callback wait ignores cancellation'),
    ('preset_ipic_name_wrong',
     ST,
     '    case YAMD_UPLOAD_PRESET_IPIC: return "ipic";\n',
     '    case YAMD_UPLOAD_PRESET_IPIC: return "ipicx";\n',
     'TC-IMG-112',
     'the iPic preset config name no longer round-trips'),
    ('preset_ipic_label_wrong',
     ST,
     '    case YAMD_UPLOAD_PRESET_IPIC: return "iPic (macOS URL scheme)";\n',
     '    case YAMD_UPLOAD_PRESET_IPIC: return "Other (CLI)";\n',
     'TC-IMG-112',
     'the iPic preset label does not mention iPic'),
    ('preset_ipic_command_nonempty',
     ST,
     '    case YAMD_UPLOAD_PRESET_IPIC: return "";\n',
     '    case YAMD_UPLOAD_PRESET_IPIC: return "ipic upload";\n',
     'TC-IMG-112',
     'the built-in iPic preset pretends to have a command'),
    ('app_ipic_requires_command',
     AP,
     '           (settings->image_upload_preset == YAMD_UPLOAD_PRESET_IPIC ||\n            settings->image_upload_command[0] != \'\\0\');\n',
     '           (settings->image_upload_preset == YAMD_UPLOAD_PRESET_IPIC &&\n            settings->image_upload_command[0] != \'\\0\');\n',
     'TC-IMG-112',
     'the built-in iPic preset is treated as unconfigured without a command'),
    ('app_ipic_store_rejects_empty',
     AP,
     '    if (preset == YAMD_UPLOAD_PRESET_IPIC) {\n        cmd[0] = \'\\0\';\n    } else {\n',
     '    if (preset == YAMD_UPLOAD_PRESET_IPIC && app == NULL) {\n        cmd[0] = \'\\0\';\n    } else {\n',
     'TC-IMG-112',
     'saving/testing the iPic preset requires a command string'),
    ('app_ipic_preview_ignored',
     AP,
     '    if (app->settings.image_upload_preset == YAMD_UPLOAD_PRESET_IPIC) {\n',
     '    if (app->settings.image_upload_preset == YAMD_UPLOAD_PRESET_IPIC &&\n        app->settings_path[0] == \'\\0\') {\n',
     'TC-IMG-112',
     'the iPic preset preview falls back to an empty command'),
    ('app_ipic_dispatch_wrong_runner',
     AP,
     '        if (job->preset == YAMD_UPLOAD_PRESET_IPIC && job->runner == app_default_upload_run)\n',
     '        if (job->preset == YAMD_UPLOAD_PRESET_IPIC && job->runner != app_default_upload_run)\n',
     'TC-IMG-112',
     'the default iPic job does not use the URL-scheme bridge'),
    ('shell_ipic_command_enabled',
     SH,
     '    io.disabled = shell->upload_settings_preset == YAMD_UPLOAD_PRESET_IPIC;\n',
     '    io.disabled = 0;\n',
     'TC-IMG-112',
     'the command field stays enabled for the built-in iPic preset'),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
