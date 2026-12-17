"""Mutations for the Preferences dialog's Image page (TC-IMG-115): prefilling
from settings, the upload-preset command default, discard vs save, persistence
of remote/rule/folder/path-style fields, upload confirmation reset, and the
canvas-focus return after closing."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

AP = "src/shell/app.c"
SH = "src/shell/shell.c"
FILES = [AP, SH]

MUTATIONS = [
    ('pref_open_wrong_remote', AP,
     "        app->shell.preferences_remote_images = app->settings.remote_images != 0;",
     "        app->shell.preferences_remote_images = true;",
     'TC-IMG-115',
     'the Image page opens with Remote images always on instead of the saved setting'),
    ('pref_open_wrong_rule', AP,
     "        app->shell.preferences_rule = app->settings.image_insert_rule;",
     "        app->shell.preferences_rule = YAMD_IMAGE_COPY;",
     'TC-IMG-115',
     'the Image page ignores the configured insert rule when opened'),
    ('pref_open_wrong_folder', AP,
     "        snprintf(app->shell.preferences_folder, sizeof app->shell.preferences_folder, \"%s\",\n                 app->settings.image_folder);",
     "        snprintf(app->shell.preferences_folder, sizeof app->shell.preferences_folder, \"%s\",\n                 \"\");",
     'TC-IMG-115',
     'the Image page opens with an empty folder instead of the configured one'),
    ('pref_open_wrong_command', AP,
     "        snprintf(app->shell.preferences_upload_command,\n                 sizeof app->shell.preferences_upload_command, \"%s\",\n                 app->settings.image_upload_command);",
     "        snprintf(app->shell.preferences_upload_command,\n                 sizeof app->shell.preferences_upload_command, \"%s\",\n                 \"\");",
     'TC-IMG-115',
     'the Image page opens with an empty upload command instead of the configured one'),
    ('pref_tool_change_keeps_command', SH,
     "    if (changed && shell->preferences_upload_preset != YAMD_UPLOAD_PRESET_CUSTOM)\n        snprintf(shell->preferences_upload_command, sizeof shell->preferences_upload_command,\n                 \"%s\", yamd_upload_preset_command(shell->preferences_upload_preset));",
     "    if (changed && shell->preferences_upload_preset == YAMD_UPLOAD_PRESET_IPIC)\n        snprintf(shell->preferences_upload_command, sizeof shell->preferences_upload_command,\n                 \"%s\", yamd_upload_preset_command(shell->preferences_upload_preset));",
     'TC-IMG-115',
     'choosing an upload tool preset does not fill its default command line'),
    ('pref_close_saves', SH,
     "    if (cui_button_ex(ctx, \"Close\", &cb)) {\n        shell->preferences_open = false;\n        shell->preferences_refocus = 1;\n    }",
     "    if (cui_button_ex(ctx, \"Close\", &cb)) {\n        shell->preferences_save_pending = 1;\n        shell->preferences_open = false;\n        shell->preferences_refocus = 1;\n    }",
     'TC-IMG-115',
     'Close saves edits instead of discarding them'),
    ('pref_escape_saves', SH,
     "    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE)) {\n        shell->preferences_open = false;\n        shell->preferences_refocus = 1;\n        return;\n    }",
     "    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE)) {\n        shell->preferences_save_pending = 1;\n        shell->preferences_open = false;\n        shell->preferences_refocus = 1;\n        return;\n    }",
     'TC-IMG-115',
     'Esc saves preferences instead of discarding them'),
    ('pref_save_wrong_remote', AP,
     "    app->settings.remote_images = remote ? 1 : 0;",
     "    app->settings.remote_images = remote ? 0 : 1;",
     'TC-IMG-115',
     'saving the Image page inverts the Remote images switch'),
    ('pref_save_ignores_rule', AP,
     "    app->settings.image_insert_rule = rule;\n    snprintf(app->settings.image_folder",
     "    app->settings.image_insert_rule = YAMD_IMAGE_KEEP;\n    snprintf(app->settings.image_folder",
     'TC-IMG-115',
     'saving the Image page ignores the chosen insert rule'),
    ('pref_save_ignores_folder', AP,
     "    snprintf(app->settings.image_folder, sizeof app->settings.image_folder, \"%s\", folder);",
     "    snprintf(app->settings.image_folder, sizeof app->settings.image_folder, \"%s\", \"\");",
     'TC-IMG-115',
     'saving the Image page drops the image folder'),
    ('pref_save_ignores_relative', AP,
     "    app->settings.image_path_relative = relative ? 1 : 0;",
     "    (void)relative;\n    app->settings.image_path_relative = 0;",
     'TC-IMG-115',
     'saving the Image page ignores the Relative paths checkbox'),
    ('pref_save_ignores_dot_prefix', AP,
     "    app->settings.image_path_dot_prefix = dot_prefix ? 1 : 0;",
     "    (void)dot_prefix;\n    app->settings.image_path_dot_prefix = 1;",
     'TC-IMG-115',
     'saving the Image page ignores the ./ prefix checkbox'),
    ('pref_save_keeps_confirmation', AP,
     "    app->settings.image_path_dot_prefix = dot_prefix ? 1 : 0;\n    yamd_doc_view_set_remote_images",
     "    app->settings.image_path_dot_prefix = dot_prefix ? 1 : 0;\n    app->settings.image_upload_confirmed = 1;\n    yamd_doc_view_set_remote_images",
     'TC-IMG-115',
     'saving preferences keeps the old upload command confirmation after the command changed'),
    ('pref_save_skips_disk', AP,
     "    if (app->settings_path[0] &&\n        !yamd_settings_save(&app->settings, app->settings_path)) {",
     "    if (app->settings_path[0] &&\n        !yamd_settings_save(&app->settings, \"\")) {",
     'TC-IMG-115',
     'Save reports success without writing config.jsonc'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
