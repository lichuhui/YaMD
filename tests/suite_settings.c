/* Settings cases: the JSON-with-comments config file for image options
 * (TC-CFG-001) and the window applying/toggling/saving them (TC-CFG-002). */
#include "test.h"

#include "core/edit_rules.h"
#include "core/md.h"
#include "service/image.h"
#include "service/settings.h"
#include "shell/app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int settings_write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    size_t len = strlen(text), wrote;
    if (!f) return 0;
    wrote = fwrite(text, 1, len, f);
    if (fclose(f) != 0) return 0;
    return wrote == len;
}

static void settings_json_escape(const char *in, char *out, size_t cap) {
    size_t at = 0;
    while (*in && at + 2 < cap) {
        if (*in == '\\' || *in == '"') out[at++] = '\\';
        out[at++] = *in++;
    }
    if (cap) out[at] = '\0';
}

static int settings_test_setenv(const char *name, const char *value) {
#if defined(_WIN32)
    return _putenv_s(name, value ? value : "") == 0;
#else
    if (!value) return unsetenv(name) == 0;
    return setenv(name, value, 1) == 0;
#endif
}

static void settings_restore_env(const char *name, const char *old) {
    (void)settings_test_setenv(name, old);
}

/* TC-CFG-001: defaults, JSONC parsing (line/block comments, trailing commas,
 * nested unknown values, string escapes), save/reload round trip, relative
 * cache directory resolved against the config directory, environment and
 * default-path override, and malformed files falling back safely. */
static void case_settings_file(void) {
    char dir[1024], cfg[1100], alt[1100], esc[2200], text[4096], out_cfg[1100];
    char rel_cfg[1100], expected[1200], eff[1200], def[1100], envcfg[1100];
    char old_env[1024], old_cfg[1024];
    const char *old_env_p, *old_cfg_p;
    yamd_settings s;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(alt, sizeof alt, "%s/altcache", dir);
    snprintf(out_cfg, sizeof out_cfg, "%s/out/config.jsonc", dir);
    settings_json_escape(alt, esc, sizeof esc);

    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(s.remote_images, 1);
    YAMD_CHECK_STR(s.cache_dir, "");

    /* Default path is a config.jsonc somewhere, and YAMD_CONFIG overrides it. */
    old_cfg_p = getenv("YAMD_CONFIG");
    if (old_cfg_p) snprintf(old_cfg, sizeof old_cfg, "%s", old_cfg_p);
    YAMD_CHECK_INT(yamd_settings_default_path(def, sizeof def), 1);
    YAMD_CHECK(strstr(def, "config.jsonc") != NULL);
    YAMD_CHECK_INT(settings_test_setenv("YAMD_CONFIG", cfg), 1);
    YAMD_CHECK_INT(yamd_settings_default_path(def, sizeof def), 1);
    YAMD_CHECK_STR(def, cfg);

    snprintf(text, sizeof text,
             "{\n"
             "  // comments and trailing commas are allowed (docs/04 4.11.2)\n"
             "  \"remote_images\": false,\n"
             "  /* the cache directory is the user's choice */\n"
             "  \"image_cache_dir\": \"%s\",\n"
             "  \"unknown\": { \"nested\": [1, true, null, \"x\"], },\n"
             "  \"count\": 12,\n"
             "}\n",
             esc);
    YAMD_CHECK_INT(settings_write_text(cfg, text), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.remote_images, 0);
    YAMD_CHECK_STR(s.cache_dir, alt);
    YAMD_CHECK_INT(yamd_settings_load_default(&s), 1);
    YAMD_CHECK_INT(s.remote_images, 0);
    YAMD_CHECK_STR(s.cache_dir, alt);

    /* Save escapes the path and reload gives the same values. */
    YAMD_CHECK_INT(yamd_settings_save(&s, out_cfg), 1);
    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(yamd_settings_load(&s, out_cfg), 1);
    YAMD_CHECK_INT(s.remote_images, 0);
    YAMD_CHECK_STR(s.cache_dir, alt);

    /* A relative cache directory is relative to the config file. */
    snprintf(rel_cfg, sizeof rel_cfg, "%s/rel.jsonc", dir);
    YAMD_CHECK_INT(
        settings_write_text(rel_cfg, "{ \"image_cache_dir\": \"relcache\" }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, rel_cfg), 1);
    snprintf(expected, sizeof expected, "%s/relcache", dir);
    YAMD_CHECK_STR(s.cache_dir, expected);

    /* %VAR% and $VAR references expand. */
    old_env_p = getenv("YAMD_TEST_CACHE");
    if (old_env_p) snprintf(old_env, sizeof old_env, "%s", old_env_p);
    YAMD_CHECK_INT(settings_test_setenv("YAMD_TEST_CACHE", alt), 1);
    YAMD_CHECK_INT(settings_write_text(
                       rel_cfg, "{ \"image_cache_dir\": \"%YAMD_TEST_CACHE%/envcache\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, rel_cfg), 1);
    snprintf(expected, sizeof expected, "%s/envcache", alt);
    YAMD_CHECK_STR(s.cache_dir, expected);
    YAMD_CHECK_INT(settings_write_text(
                       rel_cfg, "{ \"image_cache_dir\": \"$YAMD_TEST_CACHE/env2\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, rel_cfg), 1);
    snprintf(expected, sizeof expected, "%s/env2", alt);
    YAMD_CHECK_STR(s.cache_dir, expected);
    YAMD_CHECK_INT(settings_write_text(
                       rel_cfg, "{ \"image_cache_dir\": \"${YAMD_TEST_CACHE}/env3\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, rel_cfg), 1);
    snprintf(expected, sizeof expected, "%s/env3", alt);
    YAMD_CHECK_STR(s.cache_dir, expected);
    settings_restore_env("YAMD_TEST_CACHE", old_env_p ? old_env : NULL);
    settings_restore_env("YAMD_CONFIG", old_cfg_p ? old_cfg : NULL);
    (void)eff;
    snprintf(envcfg, sizeof envcfg, "%s/no-config-here.jsonc", dir);

    /* Missing files keep defaults; malformed ones fall back to defaults. */
    YAMD_CHECK_INT(yamd_settings_load(&s, envcfg), 1);
    YAMD_CHECK_INT(s.remote_images, 1);
    YAMD_CHECK_STR(s.cache_dir, "");
    YAMD_CHECK_INT(settings_write_text(rel_cfg, "{ \"remote_images\": tru }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, rel_cfg), 0);
    YAMD_CHECK_INT(s.remote_images, 1);
    YAMD_CHECK_STR(s.cache_dir, "");
    YAMD_CHECK_INT(settings_write_text(rel_cfg, "{ \"remote_images\": false } trailing\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, rel_cfg), 0);
    YAMD_CHECK_INT(s.remote_images, 1);

    yamd_test_temp_cleanup(dir);
}

/* TC-CFG-002: the window loads config.jsonc at start, applies remote and cache
 * directory settings, toggles remote images through its command (updating the
 * live view and saving the config), and applies a folder-picker choice via the
 * same settings file. */
static void case_app_settings(void) {
    char dir[1024], cfg[1100], cache1[1100], cache2[1100], esc1[2200], esc2[2200];
    char text[4096], eff[1200], rel[1100], expected[1200];
    yamd_settings saved;
    yamd_app app;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(cache1, sizeof cache1, "%s/cache-one", dir);
    snprintf(cache2, sizeof cache2, "%s/cache-two", dir);
    settings_json_escape(cache1, esc1, sizeof esc1);
    settings_json_escape(cache2, esc2, sizeof esc2);
    snprintf(text, sizeof text,
             "{\n  \"remote_images\": false,\n  \"image_cache_dir\": \"%s\"\n}\n", esc1);
    YAMD_CHECK_INT(settings_write_text(cfg, text), 1);

    yamd_app_init(&app);
    YAMD_CHECK_INT(app.settings.remote_images, 1);
    YAMD_CHECK(yamd_doc_view_image_cache(&app.shell.view) != NULL);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&app.shell.view)), 1);
    snprintf(app.settings_path, sizeof app.settings_path, "%.1023s", cfg);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(app.settings.remote_images, 0);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&app.shell.view)), 0);
    YAMD_CHECK_INT(yamd_image_cache_effective_dir(yamd_doc_view_image_cache(&app.shell.view), eff,
                                                  sizeof eff),
                   1);
    YAMD_CHECK_STR(eff, cache1);

    /* Menu command: Remote images flips the live view and writes the config. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TOGGLE_REMOTE_IMAGES), 1);
    YAMD_CHECK_INT(app.settings.remote_images, 1);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&app.shell.view)), 1);
    YAMD_CHECK_INT(yamd_settings_load(&saved, cfg), 1);
    YAMD_CHECK_INT(saved.remote_images, 1);
    YAMD_CHECK_STR(saved.cache_dir, cache1);

    /* Folder picker command: the pending choice becomes the cache directory
     * and is persisted; remote stays on. */
    snprintf(app.shell.pending_cache_dir, sizeof app.shell.pending_cache_dir, "%.1023s", cache2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SET_CACHE_DIR), 1);
    YAMD_CHECK_INT(yamd_image_cache_effective_dir(yamd_doc_view_image_cache(&app.shell.view), eff,
                                                  sizeof eff),
                   1);
    YAMD_CHECK_STR(eff, cache2);
    YAMD_CHECK_INT(yamd_settings_load(&saved, cfg), 1);
    YAMD_CHECK_INT(saved.remote_images, 1);
    YAMD_CHECK_STR(saved.cache_dir, cache2);

    /* Toggling off again persists false without disturbing the directory. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TOGGLE_REMOTE_IMAGES), 1);
    YAMD_CHECK_INT(app.settings.remote_images, 0);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&app.shell.view)), 0);
    YAMD_CHECK_INT(yamd_settings_load(&saved, cfg), 1);
    YAMD_CHECK_INT(saved.remote_images, 0);
    YAMD_CHECK_STR(saved.cache_dir, cache2);

    /* No pending directory: nothing changes. */
    app.shell.pending_cache_dir[0] = '\0';
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SET_CACHE_DIR), 0);
    YAMD_CHECK_INT(yamd_settings_load(&saved, cfg), 1);
    YAMD_CHECK_STR(saved.cache_dir, cache2);
    (void)esc2;
    (void)rel;
    (void)expected;

    yamd_app_free(&app);
    yamd_test_temp_cleanup(dir);
}

/* ---- Preferences dialog helpers (title "Preferences", inner id scope
 * "preferences"); switches use CUI's id salt 0x5D17C002. ---- */
static yamd_shell_command pref_frame(yamd_app *app, yamd_ui *ui) {
    yamd_shell_command cmd;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

static void pref_frame_n(yamd_app *app, yamd_ui *ui, int n) {
    int i;
    for (i = 0; i < n; i++) pref_frame(app, ui);
}

static void pref_click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    pref_frame_n(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    pref_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    pref_frame_n(app, ui, 2);
}

static cui_rect pref_rect_xor(yamd_ui *ui, const char *id_str, unsigned xor_salt) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Preferences") ^ 0xD1A106u));
    cui_push_id(ctx, "preferences");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str) ^ xor_salt);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static cui_rect pref_rect(yamd_ui *ui, const char *id_str) {
    return pref_rect_xor(ui, id_str, 0);
}

static void pref_click_xor(yamd_app *app, yamd_ui *ui, const char *id_str, unsigned xor_salt) {
    cui_rect r = pref_rect_xor(ui, id_str, xor_salt);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f) pref_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

static void pref_click(yamd_app *app, yamd_ui *ui, const char *id_str) {
    pref_click_xor(app, ui, id_str, 0);
}

static void pref_key(yamd_app *app, yamd_ui *ui, cui_key key) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, 0);
    pref_frame(app, ui);
    cui_input_key(ctx, key, false, 0);
    pref_frame(app, ui);
}

/* Selects a Preferences page (the CUI tab strip hashes item ids internally, so
 * tests drive the shell field the strip writes). */
static void pref_page(yamd_app *app, yamd_ui *ui, int page) {
    app->shell.preferences_page = page;
    pref_frame_n(app, ui, 2);
}

/* Replaces the text of an input field with `text`. */
static void pref_replace(yamd_app *app, yamd_ui *ui, const char *id_str, const char *text) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    pref_click(app, ui, id_str);
    cui_input_key(ctx, CUI_KEY_A, true, CUI_MOD_CTRL);
    cui_input_key(ctx, CUI_KEY_A, false, CUI_MOD_CTRL);
    pref_frame(app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    cui_input_text(ctx, text);
    pref_frame_n(app, ui, 2);
}

/* Types a number into a cui_number_ex field and commits it with Enter. */
static void pref_set_number(yamd_app *app, yamd_ui *ui, const char *id_str, const char *text) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    pref_click(app, ui, id_str);
    cui_input_key(ctx, CUI_KEY_A, true, CUI_MOD_CTRL);
    cui_input_key(ctx, CUI_KEY_A, false, CUI_MOD_CTRL);
    pref_frame(app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    cui_input_text(ctx, text);
    pref_frame(app, ui);
    pref_key(app, ui, CUI_KEY_ENTER);
    pref_frame_n(app, ui, 1);
}

/* TC-PREF-001: the Preferences pages' settings in config.jsonc: defaults for
 * session restore, dark mode, body font size, status bar, default line ending,
 * code highlighting, strict Markdown and autosave; JSONC round trip; out-of-
 * range font sizes and unknown line-ending names fall back to defaults without
 * rejecting the file. */
static void case_pref_settings_file(void) {
    char dir[1024], cfg[1100], cfg2[1100], text[4096];
    yamd_settings s;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(cfg2, sizeof cfg2, "%s/saved.jsonc", dir);
    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(s.restore_session, 1);
    YAMD_CHECK_INT(s.dark_mode, 0);
    YAMD_CHECK_INT(s.font_size, YAMD_FONT_SIZE_DEFAULT);
    YAMD_CHECK_INT(s.show_status_bar, 1);
    YAMD_CHECK_STR(s.light_theme, "github");
    YAMD_CHECK_STR(s.dark_theme, "night");
    YAMD_CHECK_INT(s.default_eol, YAMD_DEFAULT_EOL_LF);
    YAMD_CHECK_INT(s.code_highlight, 1);
    YAMD_CHECK_INT(s.markdown_strict, 0);
    YAMD_CHECK_INT(s.code_line_numbers, 1);
    YAMD_CHECK_INT(s.code_wrap, 0);
    YAMD_CHECK_STR(s.code_default_language, "");
    YAMD_CHECK_STR(s.code_last_language, "");

    snprintf(text, sizeof text,
             "{\n"
             "  \"restore_session\": false,\n"
             "  \"dark_mode\": true,\n"
             "  \"font_size\": 20,\n"
             "  \"show_status_bar\": false,\n"
             "  \"default_eol\": \"crlf\",\n"
             "  \"code_highlight\": false,\n"
             "  \"markdown_strict\": true,\n"
             "  \"light_theme\": \" solar \",\n"
             "  \"dark_theme\": \"moon\",\n"
             "  \"code_line_numbers\": false,\n"
             "  \"code_wrap\": true,\n"
             "  \"code_default_language\": \" python \",\n"
             "  \"code_last_language\": \"rust\"\n"
             "}\n");
    YAMD_CHECK_INT(settings_write_text(cfg, text), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.restore_session, 0);
    YAMD_CHECK_INT(s.dark_mode, 1);
    YAMD_CHECK_INT(s.font_size, 20);
    YAMD_CHECK_INT(s.show_status_bar, 0);
    YAMD_CHECK_STR(s.light_theme, "solar");
    YAMD_CHECK_STR(s.dark_theme, "moon");
    YAMD_CHECK_INT(s.default_eol, YAMD_DEFAULT_EOL_CRLF);
    YAMD_CHECK_INT(s.code_highlight, 0);
    YAMD_CHECK_INT(s.markdown_strict, 1);
    YAMD_CHECK_INT(s.code_line_numbers, 0);
    YAMD_CHECK_INT(s.code_wrap, 1);
    YAMD_CHECK_STR(s.code_default_language, "python");
    YAMD_CHECK_STR(s.code_last_language, "rust");

    /* Save writes every new key; a fresh load reads the same values. */
    YAMD_CHECK_INT(yamd_settings_save(&s, cfg2), 1);
    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg2), 1);
    YAMD_CHECK_INT(s.restore_session, 0);
    YAMD_CHECK_INT(s.dark_mode, 1);
    YAMD_CHECK_INT(s.font_size, 20);
    YAMD_CHECK_INT(s.show_status_bar, 0);
    YAMD_CHECK_STR(s.light_theme, "solar");
    YAMD_CHECK_STR(s.dark_theme, "moon");
    YAMD_CHECK_INT(s.default_eol, YAMD_DEFAULT_EOL_CRLF);
    YAMD_CHECK_INT(s.code_highlight, 0);
    YAMD_CHECK_INT(s.markdown_strict, 1);
    YAMD_CHECK_INT(s.code_line_numbers, 0);
    YAMD_CHECK_INT(s.code_wrap, 1);
    YAMD_CHECK_STR(s.code_default_language, "python");
    YAMD_CHECK_STR(s.code_last_language, "rust");

    YAMD_CHECK_INT(settings_write_text(cfg, "{ \"default_eol\": \"cr\" }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.default_eol, YAMD_DEFAULT_EOL_CR);
    YAMD_CHECK_INT(settings_write_text(cfg, "{ \"default_eol\": \"lf\", \"font_size\": 32 }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.default_eol, YAMD_DEFAULT_EOL_LF);
    YAMD_CHECK_INT(s.font_size, 32);

    /* Invalid values keep the defaults and the file still loads. */
    YAMD_CHECK_INT(
        settings_write_text(cfg, "{ \"font_size\": 99, \"default_eol\": \"bogus\" }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.font_size, YAMD_FONT_SIZE_DEFAULT);
    YAMD_CHECK_INT(s.default_eol, YAMD_DEFAULT_EOL_LF);
    YAMD_CHECK_INT(settings_write_text(cfg, "{ \"font_size\": 4 }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.font_size, YAMD_FONT_SIZE_DEFAULT);

    /* Invalid code language tokens are ignored (defaults kept) without
     * rejecting the file; whitespace is trimmed. */
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"code_default_language\": \"bad`lang\", "
                            "\"code_last_language\": \"bad\\nlang\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.code_default_language, "");
    YAMD_CHECK_STR(s.code_last_language, "");
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"code_default_language\": \"  js  \" }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.code_default_language, "js");

    /* Theme names are trimmed, validated as plain file names, and invalid or
     * unsafe values keep the defaults without rejecting the file. */
    {
        char out[64];
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("  solar  ", out, sizeof out), 1);
        YAMD_CHECK_STR(out, "solar");
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("my-theme.1", out, sizeof out), 1);
        YAMD_CHECK_STR(out, "my-theme.1");
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("", out, sizeof out), 0);
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("   ", out, sizeof out), 0);
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("a/b", out, sizeof out), 0);
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("a\\b", out, sizeof out), 0);
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("a:b", out, sizeof out), 0);
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("..", out, sizeof out), 0);
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("x..y", out, sizeof out), 0);
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("a*b", out, sizeof out), 0);
        YAMD_CHECK_INT(yamd_settings_clean_theme_name("a\nb", out, sizeof out), 0);
        YAMD_CHECK_INT(yamd_settings_clean_theme_name(
                           "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijkl", out,
                           sizeof out),
                       0);
    }
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"light_theme\": \"bad/name\", \"dark_theme\": \"x..y\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.light_theme, "github");
    YAMD_CHECK_STR(s.dark_theme, "night");
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"light_theme\": \"  paper \", \"dark_theme\": \"ink\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.light_theme, "paper");
    YAMD_CHECK_STR(s.dark_theme, "ink");

    yamd_test_temp_cleanup(dir);
}

/* TC-PREF-002: the window applies the Preferences settings at startup (theme,
 * font size, status bar, code highlighting, strict mode, default new-document
 * line ending) and honours restore_session: a saved session is skipped when
 * it is off and restored when it is on. */
static void case_pref_app_startup(void) {
    char dir[1024], cfg[1100], scfg[1200], doc_path[1200];
    char text[2048];
    yamd_app app;
    yamd_ui *ui;
    yamd_settings st;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(scfg, sizeof scfg, "%s/sessioncase/config.jsonc", dir);
    snprintf(doc_path, sizeof doc_path, "%s/session-doc.md", dir);
    snprintf(text, sizeof text,
             "{\n"
             "  \"restore_session\": false,\n"
             "  \"dark_mode\": true,\n"
             "  \"font_size\": 20,\n"
             "  \"show_status_bar\": false,\n"
             "  \"default_eol\": \"crlf\",\n"
             "  \"code_highlight\": false,\n"
             "  \"markdown_strict\": true,\n"
             "  \"auto_save_interval\": 0\n"
             "}\n");
    YAMD_CHECK_INT(settings_write_text(cfg, text), 1);
    ui = yamd_ui_create(900, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(app.shell.dark, 1);
    YAMD_CHECK_INT(app.shell.view.theme.kind, YAMD_THEME_DARK);
    YAMD_CHECK_INT((int)app.shell.view.layout.font_size, 20);
    YAMD_CHECK_INT(app.shell.view.layout.highlight_code, 0);
    YAMD_CHECK_INT(app.shell.view.md_strict, 1);
    YAMD_CHECK_INT(app.shell.show_status_bar, 0);
    YAMD_CHECK_INT(app.doc.eol, YAMD_EOL_CRLF);
    YAMD_CHECK_INT(app.settings.restore_session, 0);

    /* The status bar is not built while it is hidden. */
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.status_bar_built, 0);

    /* New tabs use the default line ending and Enter inserts it. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_NEW_TAB), 1);
    YAMD_CHECK_INT(app.doc.eol, YAMD_EOL_CRLF);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "a", 1));
    YAMD_CHECK_INT(yamd_edit_enter(&app.doc, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a\r\n\r\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a");
    yamd_app_free(&app);

    /* A saved session is restored with restore_session on and skipped with
     * it off. */
    YAMD_CHECK_INT(settings_write_text(doc_path, "session body\n"), 1);
    yamd_settings_defaults(&st);
    st.auto_save_interval = 0;
    st.restore_session = 1;
    YAMD_CHECK_INT(yamd_settings_save(&st, scfg), 1);
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s", scfg);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(app.doc.path, doc_path);
    YAMD_CHECK_INT(yamd_app_save_session(&app), 1);
    yamd_app_free(&app);

    YAMD_CHECK_INT(yamd_settings_load(&st, scfg), 1);
    YAMD_CHECK_INT(st.restore_session, 1);
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s", scfg);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(app.doc.path, doc_path);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "session body\n");
    yamd_app_free(&app);

    YAMD_CHECK_INT(yamd_settings_load(&st, scfg), 1);
    st.restore_session = 0;
    YAMD_CHECK_INT(yamd_settings_save(&st, scfg), 1);
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s", scfg);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK(app.doc.path == NULL);
    app.started = 0; /* do not overwrite the saved session on exit */
    yamd_app_free(&app);

    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-PREF-003: the Preferences dialog has all eight pages (General,
 * Appearance, Editor, Markdown, Files, Image, Export, Spelling), each page's
 * controls appear, Close discards edits, Save validates and persists every
 * field to config.jsonc and applies the appearance/Markdown/Files settings to
 * the live window (dark theme, font size, status bar, code highlighting,
 * strict mode, autosave timer), the View > Dark mode command persists its
 * choice, and Esc discards. */
static void case_pref_dialog_pages(void) {
    char dir[1024], cfg[1100], doc_path[1200];
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    cui_ctx *ctx;
    cui_rect sr;
    double h16, old_next;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(doc_path, sizeof doc_path, "%s/draft.md", dir);
    ui = yamd_ui_create(900, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
    yamd_settings_defaults(&app.settings);
    app.settings.auto_save_interval = 300;
    YAMD_CHECK_INT(yamd_settings_save(&app.settings, cfg), 1);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "line one\n\nline two\n", 18));
    /* A modified saved document makes the autosave timer eligible, so the
     * interval change can be seen re-arming it. */
    YAMD_CHECK(yamd_doc_set_path(&app.doc, doc_path));
    app.doc.modified = 1;
    pref_frame_n(&app, ui, 2);
    h16 = yamd_doc_view_total_height(&app.shell.view);
    YAMD_CHECK(h16 > 0.0);
    YAMD_CHECK_INT(app.autosave_armed, 1);
    old_next = app.autosave_next_at;
    YAMD_CHECK(old_next > 0.0);

    /* Changing only the font size rebuilds the layout index. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    pref_page(&app, ui, YAMD_PREF_PAGE_APPEARANCE);
    pref_set_number(&app, ui, "font-size", "18");
    pref_click(&app, ui, "Save");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(app.settings.font_size, 18);
    YAMD_CHECK_INT((int)app.shell.view.layout.font_size, 18);
    {
        double h18 = yamd_doc_view_total_height(&app.shell.view);
        YAMD_CHECK(h18 > h16);
    }

    /* Open: starts on General, every page exposes its controls. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_page, YAMD_PREF_PAGE_GENERAL);
    YAMD_CHECK(app.shell.preferences_restore_session);
    YAMD_CHECK(pref_rect(ui, "tabs").w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Restore previous session", 0x5D17C002u).w > 0.0f);

    pref_page(&app, ui, YAMD_PREF_PAGE_APPEARANCE);
    YAMD_CHECK(pref_rect_xor(ui, "Dark mode", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "light-theme").w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "dark-theme").w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "font-size").w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Show status bar", 0x5D17C002u).w > 0.0f);
    pref_page(&app, ui, YAMD_PREF_PAGE_EDITOR);
    YAMD_CHECK(pref_rect(ui, "default-eol").w > 0.0f);
    pref_page(&app, ui, YAMD_PREF_PAGE_MARKDOWN);
    YAMD_CHECK(pref_rect_xor(ui, "Highlight code blocks", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Code line numbers", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Wrap code blocks", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "code-default-language").w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Strict mode", 0x5D17C002u).w > 0.0f);
    pref_page(&app, ui, YAMD_PREF_PAGE_FILES);
    YAMD_CHECK(pref_rect(ui, "autosave-interval").w > 0.0f);
    pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    YAMD_CHECK(pref_rect(ui, "scope").w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Remote images", 0x5D17C002u).w > 0.0f);
    pref_page(&app, ui, YAMD_PREF_PAGE_EXPORT);
    YAMD_CHECK(pref_rect(ui, "Close").w > 0.0f);
    pref_page(&app, ui, YAMD_PREF_PAGE_SPELLING);
    YAMD_CHECK(pref_rect(ui, "Save").w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "Close").w > 0.0f);

    /* Edit pages, then Close: nothing changes in settings or live state. */
    pref_page(&app, ui, YAMD_PREF_PAGE_GENERAL);
    pref_click_xor(&app, ui, "Restore previous session", 0x5D17C002u);
    YAMD_CHECK_FALSE(app.shell.preferences_restore_session);
    pref_page(&app, ui, YAMD_PREF_PAGE_APPEARANCE);
    pref_click_xor(&app, ui, "Dark mode", 0x5D17C002u);
    pref_click_xor(&app, ui, "Show status bar", 0x5D17C002u);
    pref_set_number(&app, ui, "font-size", "20");
    pref_replace(&app, ui, "light-theme", "discarded");
    YAMD_CHECK_STR(app.shell.preferences_light_theme, "discarded");
    YAMD_CHECK(app.shell.preferences_dark);
    YAMD_CHECK_FALSE(app.shell.preferences_show_status_bar);
    YAMD_CHECK(app.shell.preferences_font_size == 20.0);
    pref_click(&app, ui, "Close");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(app.settings.restore_session, 1);
    YAMD_CHECK_INT(app.settings.dark_mode, 0);
    YAMD_CHECK_STR(app.settings.light_theme, "github");
    YAMD_CHECK_INT(app.settings.font_size, 18);
    YAMD_CHECK_INT(app.settings.show_status_bar, 1);
    YAMD_CHECK_INT(app.shell.dark, 0);
    YAMD_CHECK_INT((int)app.shell.view.layout.font_size, 18);
    YAMD_CHECK_INT(app.shell.show_status_bar, 1);

    /* Reopen, edit every page and Save. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_page, YAMD_PREF_PAGE_GENERAL);
    YAMD_CHECK(app.shell.preferences_restore_session);
    pref_click_xor(&app, ui, "Restore previous session", 0x5D17C002u);
    pref_page(&app, ui, YAMD_PREF_PAGE_APPEARANCE);
    YAMD_CHECK_FALSE(app.shell.preferences_dark);
    YAMD_CHECK(app.shell.preferences_font_size == 18.0);
    YAMD_CHECK(app.shell.preferences_show_status_bar);
    YAMD_CHECK_STR(app.shell.preferences_light_theme, "github");
    YAMD_CHECK_STR(app.shell.preferences_dark_theme, "night");
    pref_click_xor(&app, ui, "Dark mode", 0x5D17C002u);
    pref_click_xor(&app, ui, "Show status bar", 0x5D17C002u);
    pref_set_number(&app, ui, "font-size", "20");
    pref_replace(&app, ui, "light-theme", "solar");
    pref_replace(&app, ui, "dark-theme", "moon");
    YAMD_CHECK_STR(app.shell.preferences_light_theme, "solar");
    YAMD_CHECK_STR(app.shell.preferences_dark_theme, "moon");
    pref_page(&app, ui, YAMD_PREF_PAGE_EDITOR);
    YAMD_CHECK_INT(app.shell.preferences_default_eol, YAMD_DEFAULT_EOL_LF);
    pref_click(&app, ui, "default-eol");
    pref_key(&app, ui, CUI_KEY_DOWN);
    pref_key(&app, ui, CUI_KEY_ENTER);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_default_eol, YAMD_DEFAULT_EOL_CRLF);
    pref_page(&app, ui, YAMD_PREF_PAGE_MARKDOWN);
    YAMD_CHECK(app.shell.preferences_code_highlight);
    YAMD_CHECK_FALSE(app.shell.preferences_markdown_strict);
    YAMD_CHECK(app.shell.preferences_code_line_numbers);
    YAMD_CHECK_FALSE(app.shell.preferences_code_wrap);
    YAMD_CHECK_STR(app.shell.preferences_code_default_language, "");
    pref_click_xor(&app, ui, "Highlight code blocks", 0x5D17C002u);
    pref_click_xor(&app, ui, "Code line numbers", 0x5D17C002u);
    pref_click_xor(&app, ui, "Wrap code blocks", 0x5D17C002u);
    pref_replace(&app, ui, "code-default-language", "python");
    YAMD_CHECK_STR(app.shell.preferences_code_default_language, "python");
    pref_click_xor(&app, ui, "Strict mode", 0x5D17C002u);
    pref_page(&app, ui, YAMD_PREF_PAGE_FILES);
    YAMD_CHECK(app.shell.preferences_autosave_interval == 300.0);
    pref_set_number(&app, ui, "autosave-interval", "60");
    YAMD_CHECK(app.shell.preferences_autosave_interval == 60.0);
    pref_click(&app, ui, "Save");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.message, "Preferences saved");
    YAMD_CHECK_INT(app.settings.restore_session, 0);
    YAMD_CHECK_INT(app.settings.dark_mode, 1);
    YAMD_CHECK_STR(app.settings.light_theme, "solar");
    YAMD_CHECK_STR(app.settings.dark_theme, "moon");
    YAMD_CHECK_INT(app.settings.font_size, 20);
    YAMD_CHECK_INT(app.settings.show_status_bar, 0);
    YAMD_CHECK_INT(app.settings.default_eol, YAMD_DEFAULT_EOL_CRLF);
    YAMD_CHECK_INT(app.settings.code_highlight, 0);
    YAMD_CHECK_INT(app.settings.markdown_strict, 1);
    YAMD_CHECK_INT(app.settings.code_line_numbers, 0);
    YAMD_CHECK_INT(app.settings.code_wrap, 1);
    YAMD_CHECK_STR(app.settings.code_default_language, "python");
    YAMD_CHECK_INT(app.settings.auto_save_interval, 60);
    YAMD_CHECK_INT(app.shell.dark, 1);
    YAMD_CHECK_INT(app.shell.view.theme.kind, YAMD_THEME_DARK);
    YAMD_CHECK_INT((int)app.shell.view.layout.font_size, 20);
    YAMD_CHECK_INT(app.shell.view.layout.highlight_code, 0);
    YAMD_CHECK_INT(app.shell.view.layout.code_line_numbers, 0);
    YAMD_CHECK_INT(app.shell.view.layout.code_wrap, 1);
    YAMD_CHECK_INT(app.shell.view.md_strict, 1);
    YAMD_CHECK_INT(app.shell.show_status_bar, 0);
    /* The old 300 s timer was dropped and re-armed for 60 s. */
    YAMD_CHECK_INT(app.autosave_armed, 1);
    YAMD_CHECK(app.autosave_next_at < old_next);
    YAMD_CHECK_INT(app.shell.status_bar_built, 0);
    {
        /* The larger font re-measured the document: the index was rebuilt. */
        double h20 = yamd_doc_view_total_height(&app.shell.view);
        YAMD_CHECK(h20 > h16);
    }
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.restore_session, 0);
    YAMD_CHECK_INT(loaded.dark_mode, 1);
    YAMD_CHECK_STR(loaded.light_theme, "solar");
    YAMD_CHECK_STR(loaded.dark_theme, "moon");
    YAMD_CHECK_INT(loaded.font_size, 20);
    YAMD_CHECK_INT(loaded.show_status_bar, 0);
    YAMD_CHECK_INT(loaded.default_eol, YAMD_DEFAULT_EOL_CRLF);
    YAMD_CHECK_INT(loaded.code_highlight, 0);
    YAMD_CHECK_INT(loaded.markdown_strict, 1);
    YAMD_CHECK_INT(loaded.code_line_numbers, 0);
    YAMD_CHECK_INT(loaded.code_wrap, 1);
    YAMD_CHECK_STR(loaded.code_default_language, "python");
    YAMD_CHECK_INT(loaded.auto_save_interval, 60);

    /* View > Dark mode flips the live theme and writes dark_mode to disk. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TOGGLE_DARK), 1);
    YAMD_CHECK_INT(app.shell.dark, 0);
    YAMD_CHECK_INT(app.settings.dark_mode, 0);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.dark_mode, 0);

    /* New tabs follow the saved default line ending, and Ctrl+Shift+K's
     * command uses the saved default code language. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_NEW_TAB), 1);
    YAMD_CHECK_INT(app.doc.eol, YAMD_EOL_CRLF);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CODE_BLOCK), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```python\r\n\r\n```\r\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");

    /* Esc discards edits and closes; the saved values stay. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    pref_page(&app, ui, YAMD_PREF_PAGE_APPEARANCE);
    pref_click_xor(&app, ui, "Dark mode", 0x5D17C002u);
    pref_click_xor(&app, ui, "Show status bar", 0x5D17C002u);
    YAMD_CHECK(app.shell.preferences_dark);
    pref_key(&app, ui, CUI_KEY_ESCAPE);
    pref_frame_n(&app, ui, 1);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(app.settings.dark_mode, 0);
    YAMD_CHECK_INT(app.settings.show_status_bar, 0);
    YAMD_CHECK_INT(app.shell.show_status_bar, 0);

    /* Showing the status bar again takes effect immediately on Save. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    pref_page(&app, ui, YAMD_PREF_PAGE_APPEARANCE);
    pref_click_xor(&app, ui, "Show status bar", 0x5D17C002u);
    pref_click(&app, ui, "Save");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.settings.show_status_bar, 1);
    YAMD_CHECK_INT(app.shell.show_status_bar, 1);
    YAMD_CHECK_INT(app.shell.status_bar_built, 1);
    sr = cui_get_rect(ctx, cui_make_id(ctx, "status"));
    YAMD_CHECK(sr.w > 0.0f && sr.h > 0.0f);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.show_status_bar, 1);

    /* Out-of-range values are rejected by the app even if a caller hands
     * them to the pending save directly. */
    app.shell.preferences_font_size = 99.0;
    app.shell.preferences_save_pending = 1;
    app.shell.preferences_save_page = YAMD_PREF_PAGE_GENERAL;
    pref_frame_n(&app, ui, 1);
    YAMD_CHECK_STR(app.message, "Font size must be between 10 and 32");
    YAMD_CHECK_INT(app.settings.font_size, 20);
    app.shell.preferences_font_size = 20.0;
    app.shell.preferences_autosave_interval = (double)YAMD_AUTOSAVE_MAX + 10.0;
    app.shell.preferences_save_pending = 1;
    pref_frame_n(&app, ui, 1);
    YAMD_CHECK_STR(app.message, "Autosave interval must be between 0 and 86400 seconds");
    YAMD_CHECK_INT(app.settings.auto_save_interval, 60);
    app.shell.preferences_autosave_interval = 60.0;
    snprintf(app.shell.preferences_code_default_language,
             sizeof app.shell.preferences_code_default_language, "bad`lang");
    app.shell.preferences_save_pending = 1;
    pref_frame_n(&app, ui, 1);
    YAMD_CHECK_STR(app.message, "Invalid default code language");
    YAMD_CHECK_STR(app.settings.code_default_language, "python");
    snprintf(app.shell.preferences_code_default_language,
             sizeof app.shell.preferences_code_default_language, "python");
    snprintf(app.shell.preferences_light_theme, sizeof app.shell.preferences_light_theme,
             "bad/name");
    app.shell.preferences_save_pending = 1;
    pref_frame_n(&app, ui, 1);
    YAMD_CHECK_STR(app.message, "Invalid light theme name");
    YAMD_CHECK_STR(app.settings.light_theme, "solar");
    snprintf(app.shell.preferences_light_theme, sizeof app.shell.preferences_light_theme, "solar");
    snprintf(app.shell.preferences_dark_theme, sizeof app.shell.preferences_dark_theme, "..");
    app.shell.preferences_save_pending = 1;
    pref_frame_n(&app, ui, 1);
    YAMD_CHECK_STR(app.message, "Invalid dark theme name");
    YAMD_CHECK_STR(app.settings.dark_theme, "moon");
    snprintf(app.shell.preferences_dark_theme, sizeof app.shell.preferences_dark_theme, "moon");

    /* Strict mode is what the view parsed with: front matter is disabled, so
     * the leading `---` is a thematic break, not a front-matter block.
     * Turning strict mode off re-parses the same bytes: front matter is back. */
    {
        const char *fm = "---\ntitle: x\n---\n";
        size_t bs = 0, be = 0;
        yamd_md_node *b0;
        YAMD_CHECK(yamd_doc_set_text(&app.doc, fm, strlen(fm)));
        pref_frame_n(&app, ui, 2);
        b0 = yamd_md_block_at(app.shell.view.md, 0, &bs, &be);
        YAMD_CHECK(b0 != NULL && b0->type != YAMD_MD_FRONT_MATTER);
        YAMD_CHECK_INT(app.shell.view.md_strict, 1);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
        pref_frame_n(&app, ui, 2);
        pref_page(&app, ui, YAMD_PREF_PAGE_MARKDOWN);
        pref_click_xor(&app, ui, "Strict mode", 0x5D17C002u);
        pref_click(&app, ui, "Save");
        pref_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(app.settings.markdown_strict, 0);
        YAMD_CHECK_INT(app.shell.view.md_strict, 0);
        b0 = yamd_md_block_at(app.shell.view.md, 0, &bs, &be);
        YAMD_CHECK(b0 != NULL && b0->type == YAMD_MD_FRONT_MATTER);
    }

    /* A view fed through set_source keeps a copy of its bytes; changing strict
     * mode must drop that copy so the next sync really parses again. */
    {
        yamd_doc_view tv;
        yamd_doc tdoc;
        const char *fm = "---\ntitle: x\n---\n";
        size_t bs = 0, be = 0;
        yamd_md_node *b0;
        yamd_doc_view_init(&tv);
        yamd_doc_init(&tdoc);
        YAMD_CHECK(yamd_doc_set_text(&tdoc, fm, strlen(fm)));
        YAMD_CHECK_INT(yamd_doc_view_set_source(&tv, fm, strlen(fm)), 0);
        b0 = yamd_md_block_at(tv.md, 0, &bs, &be);
        YAMD_CHECK(b0 != NULL && b0->type == YAMD_MD_FRONT_MATTER);
        yamd_doc_view_set_markdown_strict(&tv, 1);
        YAMD_CHECK_INT(yamd_doc_view_sync(&tv, &tdoc), 0);
        b0 = yamd_md_block_at(tv.md, 0, &bs, &be);
        YAMD_CHECK(b0 != NULL && b0->type != YAMD_MD_FRONT_MATTER);
        yamd_doc_view_free(&tv);
        yamd_doc_free(&tdoc);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static const yamd_test_case k_cases[] = {
    { "TC-CFG-001", "配置读写：JSONC 注释/尾逗号/转义、缓存目录相对与环境变量展开、坏文件回退默认", 4,
      case_settings_file },
    { "TC-CFG-002", "图片设置：启动加载配置、菜单开关远程图片并保存、缓存目录选择生效并保存", 4,
      case_app_settings },
    { "TC-PREF-001", "偏好设置配置：默认值、新字段 JSONC 读写、非法字号与换行名回退默认", 4,
      case_pref_settings_file },
    { "TC-PREF-002", "偏好设置启动应用：主题/字号/状态栏/代码高亮/严格模式/新文档换行、Enter 按默认换行、restore_session 开关会话恢复", 4,
      case_pref_app_startup },
    { "TC-PREF-003", "偏好设置八个分区：控件存在、Close/Esc 丢弃、Save 校验持久化并实时生效、深色菜单切换写配置、状态栏显隐", 4,
      case_pref_dialog_pages }
};

const yamd_test_suite yamd_suite_settings = { "settings", k_cases,
                                              (int)(sizeof k_cases / sizeof k_cases[0]) };
