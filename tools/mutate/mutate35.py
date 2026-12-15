"""Mutations for user image settings (TC-CFG-001, TC-CFG-002) and the extra
image decoders (TC-IMG-006).

Run from anywhere:  python tools/mutate/mutate35.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

SETTINGS = "src/service/settings.c"
IMAGE = "src/service/image.c"
APP = "src/shell/app.c"
FILES = [SETTINGS, IMAGE, APP]

MUTATIONS = [
    (
        "nolinecomment",
        SETTINGS,
        "        if (j->at + 1 < j->len && j->s[j->at] == '/' && j->s[j->at + 1] == '/') {",
        "        if (j->at + 1 < j->len && j->s[j->at] == '#' && j->s[j->at + 1] == '/') {",
        "TC-CFG-001",
        "// comments in config.jsonc are not skipped",
    ),
    (
        "nodirsave",
        SETTINGS,
        "    if (ok) ok = settings_put_escaped(f, settings->cache_dir);",
        '    if (ok) ok = fputs("\\"\\"", f) >= 0;',
        "TC-CFG-001",
        "saving drops the configured cache directory",
    ),
    (
        "noenvpercent",
        SETTINGS,
        "        if (in[i] == '%' || in[i] == '$') {",
        "        if (in[i] == '#' || in[i] == '$') {",
        "TC-CFG-001",
        "%VAR% references in the cache directory are not expanded",
    ),
    (
        "norelative",
        SETTINGS,
        "    if (base_dir && base_dir[0]) {",
        "    if (base_dir && base_dir[0] && base_dir[1] == 0) {",
        "TC-CFG-001",
        "a relative cache directory is not resolved against the config directory",
    ),
    (
        "defaultoff",
        SETTINGS,
        "    settings->remote_images = 1;",
        "    settings->remote_images = 0;",
        "TC-CFG-001",
        "the default for remote images is off instead of on",
    ),
    (
        "noload",
        APP,
        "    if (app->settings_path[0]) (void)yamd_settings_load(&app->settings, app->settings_path);",
        '    if (app->settings_path[0]) (void)yamd_settings_load(&app->settings, "/nonexistent-yamd-config.jsonc");',
        "TC-CFG-002",
        "startup ignores config.jsonc and keeps the defaults",
    ),
    (
        "nocacheapply",
        APP,
        "    yamd_doc_view_set_image_cache_dir(&app->shell.view,\n"
        "                                      app->settings.cache_dir[0] ? app->settings.cache_dir : NULL);",
        "    yamd_doc_view_set_image_cache_dir(&app->shell.view, NULL);",
        "TC-CFG-002",
        "the configured cache directory is not handed to the view",
    ),
    (
        "notoggle",
        APP,
        "        app->settings.remote_images = !app->settings.remote_images;",
        "        app->settings.remote_images = app->settings.remote_images;",
        "TC-CFG-002",
        "the Remote images command does not flip the setting",
    ),
    (
        "nocacheset",
        APP,
        "        yamd_doc_view_set_image_cache_dir(&app->shell.view, app->settings.cache_dir);",
        "        yamd_doc_view_set_image_cache_dir(&app->shell.view, NULL);",
        "TC-CFG-002",
        "choosing a cache folder does not update the live view",
    ),
    (
        "noprogdecode",
        IMAGE,
        "    pixels = stbi_load_from_memory(bytes, (int)len, &iw, &ih, &comp, 4);",
        "    pixels = stbi_load_from_memory(bytes, 0, &iw, &ih, &comp, 4);",
        "TC-IMG-006",
        "JPEG/GIF/BMP/TGA pixels are never decoded",
    ),
    (
        "noprogprobe",
        IMAGE,
        "    if (len > (size_t)INT_MAX) return 0;",
        "    if (len > 0) return 0;",
        "TC-IMG-006",
        "non-PNG headers are never probed for their size",
    ),
    (
        "nopngdecode",
        IMAGE,
        "    if (image_is_png(bytes, len)) return yamd_png_decode(bytes, len, NULL);",
        "    if (image_is_png(bytes, len) && len == 0) return yamd_png_decode(bytes, len, NULL);",
        "TC-IMG-005",
        "PNG bytes are not sent to the project's own decoder",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
