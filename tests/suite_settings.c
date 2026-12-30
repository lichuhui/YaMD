/* Settings cases: the JSON-with-comments config file for image options
 * (TC-CFG-001) and the window applying/toggling/saving them (TC-CFG-002). */
#include "test.h"

#include <math.h>

#include "core/cmd.h"
#include "core/edit_rules.h"
#include "core/md.h"
#include "service/file.h"
#include "service/fileops.h"
#include "service/i18n.h"
#include "service/import.h"
#include "service/image.h"
#include "service/keymap.h"
#include "service/session.h"
#include "service/settings.h"
#include "shell/app.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <direct.h>
#  include <windows.h>
#else
#  include <sys/stat.h>
#endif

static int settings_mkdir(const char *path) {
#if defined(_WIN32)
    return _mkdir(path) == 0 || errno == EEXIST;
#else
    return mkdir(path, 0777) == 0 || errno == EEXIST;
#endif
}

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
    /* FR-PREF-002 */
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
    YAMD_CHECK_INT(s.remote_images, 0);
    YAMD_CHECK_STR(s.cache_dir, "");

    /* Default path is a config.jsonc somewhere, and YAMD_CONFIG overrides it. */
    old_cfg_p = getenv("YAMD_CONFIG");
    if (old_cfg_p) do { char *dst_p = old_cfg; size_t mn = strlen(old_cfg_p); if (mn >= sizeof old_cfg) mn = sizeof old_cfg - 1; memcpy(dst_p, old_cfg_p, mn); dst_p[mn] = '\0'; } while (0);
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
    if (old_env_p) do { char *dst_p = old_env; size_t mn = strlen(old_env_p); if (mn >= sizeof old_env) mn = sizeof old_env - 1; memcpy(dst_p, old_env_p, mn); dst_p[mn] = '\0'; } while (0);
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
    YAMD_CHECK_INT(s.remote_images, 0);
    YAMD_CHECK_STR(s.cache_dir, "");
    YAMD_CHECK_INT(settings_write_text(rel_cfg, "{ \"remote_images\": tru }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, rel_cfg), 0);
    YAMD_CHECK_INT(s.remote_images, 0);
    YAMD_CHECK_STR(s.cache_dir, "");
    YAMD_CHECK_INT(settings_write_text(rel_cfg, "{ \"remote_images\": false } trailing\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, rel_cfg), 0);
    YAMD_CHECK_INT(s.remote_images, 0);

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
    YAMD_CHECK_INT(app.settings.remote_images, 0);
    YAMD_CHECK(yamd_doc_view_image_cache(&app.shell.view) != NULL);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&app.shell.view)), 0);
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
    cui_input_key(ctx, CUI_KEY_A, true, CUI_MOD_PRIMARY);
    cui_input_key(ctx, CUI_KEY_A, false, CUI_MOD_PRIMARY);
    pref_frame(app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    cui_input_text(ctx, text);
    pref_frame_n(app, ui, 2);
}

/* Types a number into a cui_number_ex field and commits it with Enter. */
static void pref_set_number(yamd_app *app, yamd_ui *ui, const char *id_str, const char *text) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    pref_click(app, ui, id_str);
    cui_input_key(ctx, CUI_KEY_A, true, CUI_MOD_PRIMARY);
    cui_input_key(ctx, CUI_KEY_A, false, CUI_MOD_PRIMARY);
    pref_frame(app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    cui_input_text(ctx, text);
    pref_frame(app, ui);
    pref_key(app, ui, CUI_KEY_ENTER);
    pref_frame_n(app, ui, 1);
}

/* Picks the dropdown's last "Custom CSS file name..." item (monotonic steps from
 * the current preset index so wrap behaviour never matters) and types `text`
 * into the custom theme filename input that expands below the dropdown. */
static void pref_set_custom_theme(yamd_app *app, yamd_ui *ui, int dark, const char *text) {
    static const char *const k_presets[] = {
        "github", "newsprint", "night", "pixyll", "whitey", "gothic"
    };
    const char *cur = dark ? app->shell.preferences_dark_theme : app->shell.preferences_light_theme;
    const char *cid = dark ? "dark-theme-custom" : "light-theme-custom";
    int s0 = 0, p, steps, k;
    for (p = 0; p < 6; p++) {
        if (strcmp(cur, k_presets[p]) == 0) { s0 = p; break; }
    }
    if (!app->shell.preferences_theme_custom_ui[dark]) {
        steps = 6 - s0;
        pref_click(app, ui, dark ? "dark-theme" : "light-theme");
        for (k = 0; k < steps; k++) pref_key(app, ui, CUI_KEY_DOWN);
        pref_key(app, ui, CUI_KEY_ENTER);
        pref_frame_n(app, ui, 2);
    }
    YAMD_CHECK(app->shell.preferences_theme_custom_ui[dark]);
    pref_replace(app, ui, cid, text);
    pref_frame_n(app, ui, 2);
}

/* TC-PREF-001: the Preferences pages' settings in config.jsonc: defaults for
 * session restore, dark mode, body font size, status bar, default line ending,
 * code highlighting, strict Markdown and autosave; JSONC round trip; out-of-
 * range font sizes and unknown line-ending names fall back to defaults without
 * rejecting the file. */
static void case_pref_settings_file(void) {
    /* FR-PREF-002, FR-UI-005 */
    char dir[1024], cfg[1100], cfg2[1100], text[4096];
    char saved_font[YAMD_FONT_FAMILY_MAX];
    yamd_settings s;

    saved_font[0] = '\0';
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(cfg2, sizeof cfg2, "%s/saved.jsonc", dir);
    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(s.restore_session, 1);
    YAMD_CHECK_INT(s.dark_mode, 0);
    YAMD_CHECK_INT(s.font_size, YAMD_FONT_SIZE_DEFAULT);
    YAMD_CHECK_INT(s.content_width, YAMD_CONTENT_WIDTH_DEFAULT);
    YAMD_CHECK_STR(s.font_family, "");
    /* The body-font catalogue is scanned from the installed font folders, not
     * a fixed shortlist: ids are unique family names that round-trip through
     * the lookup, every listed face is available, and index 0 stays the empty
     * platform-default choice. */
    {
        int count = yamd_font_choice_count(), a, b, ok = 1;
        YAMD_CHECK(count >= 1);
        YAMD_CHECK_STR(yamd_font_choice_id(0), "");
        YAMD_CHECK(yamd_font_choice_label(0) == NULL);
        YAMD_CHECK_INT(yamd_font_choice_available(0), 1);
        YAMD_CHECK_INT(yamd_font_choice_index(""), 0);
        YAMD_CHECK_INT(yamd_font_choice_index("no-such-font"), -1);
        for (a = 1; a < count; a++) {
            const char *id = yamd_font_choice_id(a);
            const char *label = yamd_font_choice_label(a);
            if (!id || !id[0] || !label || !label[0]) ok = 0;
            if (!yamd_font_choice_available(a)) ok = 0;
            if (yamd_font_choice_index(id) != a) ok = 0;
            for (b = a + 1; b < count; b++)
                if (strcmp(id, yamd_font_choice_id(b)) == 0) ok = 0;
        }
        YAMD_CHECK(ok);
    }
    YAMD_CHECK_INT(s.show_status_bar, 1);
    YAMD_CHECK_STR(s.light_theme, "github");
    YAMD_CHECK_STR(s.dark_theme, "night");
    YAMD_CHECK_INT(s.default_eol, YAMD_DEFAULT_EOL_LF);
    YAMD_CHECK_INT(s.auto_pair_brackets, 1);
    YAMD_CHECK_INT(s.auto_pair_markdown, 1);
    YAMD_CHECK_INT(s.smart_quotes, 0);
    YAMD_CHECK_INT(s.smart_dashes, 0);
    YAMD_CHECK_INT(s.export_opts.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(s.export_opts.include_theme, 1);
    YAMD_CHECK_INT(s.export_opts.outline, 0);
    YAMD_CHECK_INT(s.export_opts.embed_images, 0);
    YAMD_CHECK_INT(s.export_opts.strict, 0);
    YAMD_CHECK_STR(s.export_opts.theme, "");
    YAMD_CHECK_STR(s.export_opts.head_extra, "");
    YAMD_CHECK_STR(s.export_opts.body_extra, "");
    YAMD_CHECK_INT(s.export_opts.image_width, 640);
    YAMD_CHECK_INT(s.export_opts.image_font_size, 16);
    YAMD_CHECK_INT(s.export_opts.image_quality, 90);
    YAMD_CHECK_INT(s.export_opts.pdf_page_break_h1, 0);
    YAMD_CHECK_INT(s.export_opts.pdf_bookmarks, 1);
    YAMD_CHECK_STR(s.export_opts.pdf_paper, "a4");
    YAMD_CHECK_STR(s.export_opts.pdf_margins, "57");
    YAMD_CHECK_STR(s.export_opts.pdf_header, "");
    YAMD_CHECK_STR(s.export_opts.pdf_footer, "");
    YAMD_CHECK_STR(s.export_opts.pdf_title, "");
    YAMD_CHECK_STR(s.export_opts.pdf_author, "");
    YAMD_CHECK_STR(s.export_opts.pdf_subject, "");
    YAMD_CHECK_STR(s.export_opts.pdf_keywords, "");
    YAMD_CHECK_STR(s.export_dir, "");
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
             "  \"auto_pair_brackets\": false,\n"
             "  \"auto_pair_markdown\": false,\n"
             "  \"smart_quotes\": true,\n"
             "  \"smart_dashes\": true,\n"
             "  \"code_highlight\": false,\n"
             "  \"markdown_strict\": true,\n"
             "  \"light_theme\": \" solar \",\n"
             "  \"dark_theme\": \"moon\",\n"
             "  \"code_line_numbers\": false,\n"
             "  \"code_wrap\": true,\n"
             "  \"code_default_language\": \" python \",\n"
             "  \"code_last_language\": \"rust\",\n"
             "  \"export_format\": \"html\",\n"
             "  \"export_include_theme\": false,\n"
             "  \"export_outline\": true,\n"
             "  \"export_embed_images\": true,\n"
             "  \"export_strict\": true,\n"
             "  \"export_head_extra\": \"<meta name=\\\"x\\\">\",\n"
             "  \"export_body_extra\": \"<footer>&amp;</footer>\",\n"
             "  \"export_image_width\": 480,\n"
             "  \"export_image_font_size\": 12,\n"
             "  \"export_image_quality\": 35,\n"
             "  \"export_image_format\": \"jpeg\",\n"
             "  \"export_pdf_page_break_h1\": true,\n"
             "  \"export_pdf_bookmarks\": false,\n"
             "  \"export_pdf_paper\": \"letter\",\n"
             "  \"export_pdf_margins\": \"10,20,30,40\",\n"
             "  \"export_pdf_header\": \"H {title} {page}\",\n"
             "  \"export_pdf_footer\": \"F {pages}\",\n"
             "  \"export_pdf_title\": \"Doc Title\",\n"
             "  \"export_pdf_author\": \"Me\",\n"
             "  \"export_pdf_subject\": \"Subj\",\n"
             "  \"export_pdf_keywords\": \"k1 k2\",\n"
             "  \"export_theme\": \" solar \",\n"
             "  \"export_dir\": \"exports\",\n"
             "  \"content_width\": 900\n"
             "}\n");
    YAMD_CHECK_INT(settings_write_text(cfg, text), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.restore_session, 0);
    YAMD_CHECK_INT(s.dark_mode, 1);
    YAMD_CHECK_INT(s.font_size, 20);
    YAMD_CHECK_INT(s.content_width, 900);
    YAMD_CHECK_STR(s.font_family, "");
    YAMD_CHECK_INT(s.show_status_bar, 0);
    YAMD_CHECK_STR(s.light_theme, "solar");
    YAMD_CHECK_STR(s.dark_theme, "moon");
    YAMD_CHECK_INT(s.default_eol, YAMD_DEFAULT_EOL_CRLF);
    YAMD_CHECK_INT(s.auto_pair_brackets, 0);
    YAMD_CHECK_INT(s.auto_pair_markdown, 0);
    YAMD_CHECK_INT(s.smart_quotes, 1);
    YAMD_CHECK_INT(s.smart_dashes, 1);
    YAMD_CHECK_INT(s.code_highlight, 0);
    YAMD_CHECK_INT(s.markdown_strict, 1);
    YAMD_CHECK_INT(s.code_line_numbers, 0);
    YAMD_CHECK_INT(s.code_wrap, 1);
    YAMD_CHECK_STR(s.code_default_language, "python");
    YAMD_CHECK_STR(s.code_last_language, "rust");
    YAMD_CHECK_INT(s.export_opts.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(s.export_opts.include_theme, 0);
    YAMD_CHECK_INT(s.export_opts.outline, 1);
    YAMD_CHECK_INT(s.export_opts.embed_images, 1);
    YAMD_CHECK_INT(s.export_opts.strict, 1);
    YAMD_CHECK_STR(s.export_opts.head_extra, "<meta name=\"x\">");
    YAMD_CHECK_STR(s.export_opts.body_extra, "<footer>&amp;</footer>");
    YAMD_CHECK_INT(s.export_opts.image_width, 480);
    YAMD_CHECK_INT(s.export_opts.image_font_size, 12);
    YAMD_CHECK_INT(s.export_opts.image_quality, 35);
    YAMD_CHECK_INT(s.export_opts.image_format, YAMD_IMAGE_FORMAT_JPEG);
    YAMD_CHECK_INT(s.export_opts.pdf_page_break_h1, 1);
    YAMD_CHECK_INT(s.export_opts.pdf_bookmarks, 0);
    YAMD_CHECK_STR(s.export_opts.pdf_paper, "letter");
    YAMD_CHECK_STR(s.export_opts.pdf_margins, "10,20,30,40");
    YAMD_CHECK_STR(s.export_opts.pdf_header, "H {title} {page}");
    YAMD_CHECK_STR(s.export_opts.pdf_footer, "F {pages}");
    YAMD_CHECK_STR(s.export_opts.pdf_title, "Doc Title");
    YAMD_CHECK_STR(s.export_opts.pdf_author, "Me");
    YAMD_CHECK_STR(s.export_opts.pdf_subject, "Subj");
    YAMD_CHECK_STR(s.export_opts.pdf_keywords, "k1 k2");
    YAMD_CHECK_STR(s.export_opts.theme, "solar");
    {
        char exports[1200];
        snprintf(exports, sizeof exports, "%s/exports", dir);
        YAMD_CHECK_STR(s.export_dir, exports);
    }

    /* Save writes every new key; a fresh load reads the same values. Pick the
     * first body font installed here so the round trip runs on every OS. */
    {
        int fi;
        for (fi = 1; fi < yamd_font_choice_count(); fi++) {
            if (!yamd_font_choice_available(fi)) continue;
            do { char *dst_p = saved_font; size_t mn = strlen(yamd_font_choice_id(fi)); if (mn >= sizeof saved_font) mn = sizeof saved_font - 1; memcpy(dst_p, yamd_font_choice_id(fi), mn); dst_p[mn] = '\0'; } while (0);
            do { char *dst_p = s.font_family; size_t mn = strlen(saved_font); if (mn >= sizeof s.font_family) mn = sizeof s.font_family - 1; memcpy(dst_p, saved_font, mn); dst_p[mn] = '\0'; } while (0);
            break;
        }
    }
    YAMD_CHECK_INT(yamd_settings_save(&s, cfg2), 1);
    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg2), 1);
    YAMD_CHECK_INT(s.restore_session, 0);
    YAMD_CHECK_INT(s.dark_mode, 1);
    YAMD_CHECK_INT(s.font_size, 20);
    YAMD_CHECK_INT(s.content_width, 900);
    YAMD_CHECK_STR(s.font_family, saved_font);
    YAMD_CHECK_INT(s.show_status_bar, 0);
    YAMD_CHECK_STR(s.light_theme, "solar");
    YAMD_CHECK_STR(s.dark_theme, "moon");
    YAMD_CHECK_INT(s.default_eol, YAMD_DEFAULT_EOL_CRLF);
    YAMD_CHECK_INT(s.auto_pair_brackets, 0);
    YAMD_CHECK_INT(s.auto_pair_markdown, 0);
    YAMD_CHECK_INT(s.smart_quotes, 1);
    YAMD_CHECK_INT(s.smart_dashes, 1);
    YAMD_CHECK_INT(s.code_highlight, 0);
    YAMD_CHECK_INT(s.markdown_strict, 1);
    YAMD_CHECK_INT(s.code_line_numbers, 0);
    YAMD_CHECK_INT(s.code_wrap, 1);
    YAMD_CHECK_STR(s.code_default_language, "python");
    YAMD_CHECK_STR(s.code_last_language, "rust");
    YAMD_CHECK_INT(s.export_opts.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(s.export_opts.include_theme, 0);
    YAMD_CHECK_INT(s.export_opts.outline, 1);
    YAMD_CHECK_INT(s.export_opts.embed_images, 1);
    YAMD_CHECK_INT(s.export_opts.strict, 1);
    YAMD_CHECK_STR(s.export_opts.head_extra, "<meta name=\"x\">");
    YAMD_CHECK_STR(s.export_opts.body_extra, "<footer>&amp;</footer>");
    YAMD_CHECK_INT(s.export_opts.image_width, 480);
    YAMD_CHECK_INT(s.export_opts.image_font_size, 12);
    YAMD_CHECK_INT(s.export_opts.image_quality, 35);
    YAMD_CHECK_INT(s.export_opts.image_format, YAMD_IMAGE_FORMAT_JPEG);
    YAMD_CHECK_INT(s.export_opts.pdf_page_break_h1, 1);
    YAMD_CHECK_INT(s.export_opts.pdf_bookmarks, 0);
    YAMD_CHECK_STR(s.export_opts.pdf_paper, "letter");
    YAMD_CHECK_STR(s.export_opts.pdf_margins, "10,20,30,40");
    YAMD_CHECK_STR(s.export_opts.pdf_header, "H {title} {page}");
    YAMD_CHECK_STR(s.export_opts.pdf_footer, "F {pages}");
    YAMD_CHECK_STR(s.export_opts.pdf_title, "Doc Title");
    YAMD_CHECK_STR(s.export_opts.pdf_author, "Me");
    YAMD_CHECK_STR(s.export_opts.pdf_subject, "Subj");
    YAMD_CHECK_STR(s.export_opts.pdf_keywords, "k1 k2");
    YAMD_CHECK_STR(s.export_opts.theme, "solar");
    {
        char exports[1200];
        snprintf(exports, sizeof exports, "%s/exports", dir);
        YAMD_CHECK_STR(s.export_dir, exports);
    }

    /* Export option switches are independent; an unknown format keeps the
     * default and over-long extra fragments are ignored without rejecting
     * the file. */
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"export_outline\": true, \"export_strict\": false, "
                            "\"export_include_theme\": false, \"export_embed_images\": true, "
                            "\"font_family\": \"no-such-font\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.font_family, "");
    YAMD_CHECK_INT(s.export_opts.outline, 1);
    YAMD_CHECK_INT(s.export_opts.strict, 0);
    YAMD_CHECK_INT(s.export_opts.include_theme, 0);
    YAMD_CHECK_INT(s.export_opts.embed_images, 1);
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"export_format\": \"pdf\", "
                            "\"export_head_extra\": \"kept\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.export_opts.format, YAMD_EXPORT_PDF);
    YAMD_CHECK_STR(s.export_opts.head_extra, "kept");
    {
        char longcfg[4096];
        size_t at = 0, k;
        static const char prefix[] =
            "{ \"export_format\": \"bogus\", \"export_head_extra\": \"";
        memcpy(longcfg + at, prefix, sizeof prefix - 1);
        at += sizeof prefix - 1;
        for (k = 0; k < YAMD_EXPORT_EXTRA_MAX + 20 && at + 8 < sizeof longcfg; k++)
            longcfg[at++] = 'x';
        memcpy(longcfg + at, "\" }\n", 5);
        at += 4;
        longcfg[at] = '\0';
        YAMD_CHECK_INT(settings_write_text(cfg, longcfg), 1);
    }
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.export_opts.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_STR(s.export_opts.head_extra, "");

    /* Unsafe export theme names and invalid PDF paper/margins are ignored; a
     * relative export folder resolves against the config directory; multi-line
     * fragments survive the JSONC round trip. */
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"export_theme\": \"bad/name\", \"export_dir\": \"sub\", "
                            "\"export_pdf_paper\": \"bogus\", \"export_pdf_margins\": \"1,2\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.export_opts.theme, "");
    YAMD_CHECK_STR(s.export_opts.pdf_paper, "a4");
    YAMD_CHECK_STR(s.export_opts.pdf_margins, "57");
    {
        char sub[1200];
        snprintf(sub, sizeof sub, "%s/sub", dir);
        YAMD_CHECK_STR(s.export_dir, sub);
    }
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"export_image_width\": 10, \"export_image_font_size\": 999, "
                            "\"export_image_quality\": 0, "
                            "\"export_image_format\": \"bogus\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.export_opts.image_width, 640);
    YAMD_CHECK_INT(s.export_opts.image_font_size, 16);
    YAMD_CHECK_INT(s.export_opts.image_quality, 90);
    YAMD_CHECK_INT(s.export_opts.image_format, YAMD_IMAGE_FORMAT_PNG);
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"export_pdf_paper\": \"300x400\", "
                            "\"export_pdf_margins\": \"12\", \"export_pdf_title\": \"T\" }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.export_opts.pdf_paper, "300x400");
    YAMD_CHECK_STR(s.export_opts.pdf_margins, "12");
    YAMD_CHECK_STR(s.export_opts.pdf_title, "T");
    {
        char multi_head[] = "<meta name=\"a\">\n<meta name=\"b\">";
        char multi_body[] = "<footer>\n  <p>x</p>\n</footer>";
        yamd_settings_defaults(&s);
        do { char *dst_p = s.export_opts.head_extra; size_t mn = strlen(multi_head); if (mn >= sizeof s.export_opts.head_extra) mn = sizeof s.export_opts.head_extra - 1; memcpy(dst_p, multi_head, mn); dst_p[mn] = '\0'; } while (0);
        do { char *dst_p = s.export_opts.body_extra; size_t mn = strlen(multi_body); if (mn >= sizeof s.export_opts.body_extra) mn = sizeof s.export_opts.body_extra - 1; memcpy(dst_p, multi_body, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_settings_save(&s, cfg2), 1);
        yamd_settings_defaults(&s);
        YAMD_CHECK_INT(yamd_settings_load(&s, cfg2), 1);
        YAMD_CHECK_STR(s.export_opts.head_extra, multi_head);
        YAMD_CHECK_STR(s.export_opts.body_extra, multi_body);
        YAMD_CHECK_INT(s.export_opts.include_theme, 1);
    }

    /* The two auto-pair switches are independent. */
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"auto_pair_brackets\": true, \"auto_pair_markdown\": false }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.auto_pair_brackets, 1);
    YAMD_CHECK_INT(s.auto_pair_markdown, 0);
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"auto_pair_brackets\": false, \"auto_pair_markdown\": true }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.auto_pair_brackets, 0);
    YAMD_CHECK_INT(s.auto_pair_markdown, 1);

    /* The two smart-punctuation switches are independent too. */
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"smart_quotes\": true, \"smart_dashes\": false }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.smart_quotes, 1);
    YAMD_CHECK_INT(s.smart_dashes, 0);
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"smart_quotes\": false, \"smart_dashes\": true }\n"),
                   1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.smart_quotes, 0);
    YAMD_CHECK_INT(s.smart_dashes, 1);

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
    YAMD_CHECK_INT(settings_write_text(
                       cfg, "{ \"content_width\": 359, \"dark_mode\": true }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.content_width, YAMD_CONTENT_WIDTH_DEFAULT);
    YAMD_CHECK_INT(s.dark_mode, 1);
    YAMD_CHECK_INT(settings_write_text(cfg, "{ \"content_width\": 2001 }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.content_width, YAMD_CONTENT_WIDTH_DEFAULT);
    YAMD_CHECK_INT(settings_write_text(cfg, "{ \"content_width\": 360 }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.content_width, 360);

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
    /* FR-FILE-004, FR-FILE-019, FR-UI-006 */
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
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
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
    do { char *dst_p = app.settings_path; size_t mn = strlen(scfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, scfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(app.doc.path, doc_path);
    YAMD_CHECK_INT(yamd_app_save_session(&app), 1);
    yamd_app_free(&app);

    YAMD_CHECK_INT(yamd_settings_load(&st, scfg), 1);
    YAMD_CHECK_INT(st.restore_session, 1);
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(scfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, scfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(app.doc.path, doc_path);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "session body\n");
    yamd_app_free(&app);

    YAMD_CHECK_INT(yamd_settings_load(&st, scfg), 1);
    st.restore_session = 0;
    YAMD_CHECK_INT(yamd_settings_save(&st, scfg), 1);
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(scfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, scfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK(app.doc.path == NULL);
    /* Exiting with restore_session off must not overwrite the saved session. */
    yamd_app_free(&app);
    {
        char sesspath[1300];
        yamd_session preserved;
        YAMD_CHECK_INT(yamd_session_path_from_config(scfg, sesspath, sizeof sesspath), 1);
        YAMD_CHECK_INT(yamd_session_read(sesspath, &preserved), 1);
        YAMD_CHECK_INT(preserved.tab_count, 1);
        if (preserved.tab_count == 1) YAMD_CHECK_STR(preserved.tabs[0].path, doc_path);
        yamd_session_free(&preserved);
    }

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
    /* FR-CODE-003, FR-CODE-004, FR-PREF-001, FR-UI-004, FR-UI-005, FR-UI-006, FR-WYS-020 */
    char dir[1024], cfg[1100], doc_path[1200];
    char picked_font[YAMD_FONT_FAMILY_MAX];
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    cui_ctx *ctx;
    cui_rect sr;
    double h16, old_next;
    picked_font[0] = '\0';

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
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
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
    pref_set_number(&app, ui, "content-width", "880");
    pref_click(&app, ui, "Save");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(app.settings.font_size, 18);
    YAMD_CHECK_INT(app.settings.content_width, 880);
    YAMD_CHECK(app.shell.view.preferred_width == 880.0);
    {
        yamd_settings reloaded;
        YAMD_CHECK_INT(yamd_settings_load(&reloaded, app.settings_path), 1);
        YAMD_CHECK_INT(reloaded.content_width, 880);
    }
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
    YAMD_CHECK(pref_rect(ui, "preferences-nav").w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "General", 0x4A570005u).w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Appearance", 0x4A570005u).w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Shortcuts", 0x4A570005u).w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Restore previous session", 0x5D17C002u).w > 0.0f);
    /* The left navigation column switches pages on click. */
    pref_click_xor(&app, ui, "Appearance", 0x4A570005u);
    YAMD_CHECK_INT(app.shell.preferences_page, YAMD_PREF_PAGE_APPEARANCE);
    YAMD_CHECK(pref_rect(ui, "font-size").w > 0.0f);
    pref_click_xor(&app, ui, "General", 0x4A570005u);
    YAMD_CHECK_INT(app.shell.preferences_page, YAMD_PREF_PAGE_GENERAL);
    YAMD_CHECK(pref_rect_xor(ui, "Restore previous session", 0x5D17C002u).w > 0.0f);

    pref_page(&app, ui, YAMD_PREF_PAGE_APPEARANCE);
    YAMD_CHECK(pref_rect_xor(ui, "Dark mode", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "light-theme").w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "dark-theme").w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "font-family").w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "font-size").w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "content-width").w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Show status bar", 0x5D17C002u).w > 0.0f);
    pref_page(&app, ui, YAMD_PREF_PAGE_EDITOR);
    YAMD_CHECK(pref_rect(ui, "default-eol").w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Auto pair brackets", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Auto pair markdown", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Smart quotes", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Smart dashes", 0x5D17C002u).w > 0.0f);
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
    YAMD_CHECK(pref_rect(ui, "export-dir").w > 0.0f);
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
    pref_set_number(&app, ui, "content-width", "980");
    pref_set_custom_theme(&app, ui, 0, "discarded");
    YAMD_CHECK_STR(app.shell.preferences_light_theme, "discarded");
    YAMD_CHECK(app.shell.preferences_dark);
    YAMD_CHECK_FALSE(app.shell.preferences_show_status_bar);
    YAMD_CHECK(app.shell.preferences_font_size == 20.0);
    YAMD_CHECK(app.shell.preferences_content_width == 980.0);
    pref_click(&app, ui, "Close");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(app.settings.restore_session, 1);
    YAMD_CHECK_INT(app.settings.dark_mode, 0);
    YAMD_CHECK_STR(app.settings.light_theme, "github");
    YAMD_CHECK_INT(app.settings.font_size, 18);
    YAMD_CHECK_INT(app.settings.content_width, 880);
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
    pref_set_custom_theme(&app, ui, 0, "solar");
    pref_set_custom_theme(&app, ui, 1, "moon");
    YAMD_CHECK_STR(app.shell.preferences_light_theme, "solar");
    YAMD_CHECK_STR(app.shell.preferences_dark_theme, "moon");
    {
        int fi;
        for (fi = 1; fi < yamd_font_choice_count(); fi++) {
            if (!yamd_font_choice_available(fi)) continue;
            do { char *dst_p = picked_font; size_t mn = strlen(yamd_font_choice_id(fi)); if (mn >= sizeof picked_font) mn = sizeof picked_font - 1; memcpy(dst_p, yamd_font_choice_id(fi), mn); dst_p[mn] = '\0'; } while (0);
            break;
        }
        if (picked_font[0]) {
            pref_click(&app, ui, "font-family");
            pref_key(&app, ui, CUI_KEY_DOWN);
            pref_key(&app, ui, CUI_KEY_ENTER);
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(app.shell.preferences_font_family, picked_font);
        }
    }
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
    YAMD_CHECK_STR(app.settings.font_family, picked_font);
    YAMD_CHECK_STR(app.view_font_choice, picked_font);
    YAMD_CHECK(app.view_fonts != NULL);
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
    app.shell.preferences_content_width = 50.0;
    app.shell.preferences_save_pending = 1;
    app.shell.preferences_save_page = YAMD_PREF_PAGE_GENERAL;
    pref_frame_n(&app, ui, 1);
    YAMD_CHECK_STR(app.message, "Content width must be between 360 and 2000");
    YAMD_CHECK_INT(app.settings.content_width, 880);
    app.shell.preferences_content_width = 880.0;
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

/* ---- Custom keybinding tests (TC-CMD-003/004/005, FR-CMD-002) ----------- */

static cui_key settings_cui_key_from_hotkey(yamd_hotkey_key key) {
    /* service/keymap's key enum mirrors CUI's order deliberately (the shell
     * adapter has an explicit switch; tests may use the ordinal directly). */
    return (cui_key)(int)key;
}

static int settings_cui_mods_from_hotkey(int mods) {
    int out = 0;
    if (mods & YAMD_HOTKEY_MOD_SHIFT) out |= CUI_MOD_SHIFT;
    if (mods & YAMD_HOTKEY_MOD_ALT) out |= CUI_MOD_ALT;
#if defined(__APPLE__)
    if (mods & YAMD_HOTKEY_MOD_PRIMARY) out |= CUI_MOD_PRIMARY;
    if (mods & YAMD_HOTKEY_MOD_CTRL) out |= CUI_MOD_CTRL;
    if (mods & YAMD_HOTKEY_MOD_SUPER) out |= CUI_MOD_SUPER;
#else
    if (mods & (YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_CTRL)) out |= CUI_MOD_PRIMARY;
    if (mods & YAMD_HOTKEY_MOD_SUPER) out |= CUI_MOD_SUPER;
#endif
    return out;
}

/* Sends a real accelerator through CUI's input path and returns the command
 * the frame reported; the key is released afterwards. */
static yamd_shell_command key_cmd(yamd_app *app, yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command cmd;
    cui_input_key(ctx, key, true, mods);
    cmd = pref_frame(app, ui);
    cui_input_key(ctx, key, false, mods);
    pref_frame(app, ui);
    return cmd;
}

static void pref_record_combo(yamd_app *app, yamd_ui *ui, const char *id_str, cui_key key,
                              int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    pref_click(app, ui, id_str);
    cui_input_key(ctx, key, true, mods);
    pref_frame(app, ui);
    cui_input_key(ctx, key, false, mods);
    pref_frame(app, ui);
}

/* TC-CMD-004: keybinding parsing, defaults, override loading, conflict
 * detection, persistence and malformed-input safety (FR-CMD-002, docs/03
 * §3.8.4). */
static void case_keymap_conflicts(void) {
    /* FR-CMD-002 */
    char dir[1024], cfg[1100], kb[1100], kb2[1100], text[2048], sub[600];
    yamd_keymap km, fresh;
    yamd_hotkey hk, def, list[2];
    const char *combo;
    int i, cmd;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(kb, sizeof kb, "%s/keybindings.jsonc", dir);
    snprintf(kb2, sizeof kb2, "%s/other.jsonc", dir);

    /* Every command in the table has a unique kebab-case name that maps back. */
    for (i = 0; i < (int)yamd_cmd_table_count; i++) {
        const char *name = yamd_cmd_name(yamd_cmd_table[i].id);
        YAMD_CHECK(name != NULL && name[0] != '\0');
        if (name) {
            YAMD_CHECK_STR(name, yamd_cmd_name(yamd_cmd_table[i].id));
            YAMD_CHECK_INT(yamd_cmd_from_name(name), yamd_cmd_table[i].id);
            YAMD_CHECK(strstr(name, " ") == NULL);
        }
    }
    YAMD_CHECK_INT(yamd_cmd_from_name("no-such-command"), YAMD_CMD_NONE);
    YAMD_CHECK(yamd_cmd_name(YAMD_CMD_NONE) == NULL);
    YAMD_CHECK(yamd_cmd_name(YAMD_CMD_COUNT) == NULL);
    YAMD_CHECK_INT(yamd_cmd_from_name("save"), YAMD_CMD_SAVE);
    YAMD_CHECK_INT(yamd_cmd_from_name("heading-1"), YAMD_CMD_HEADING_1);
    YAMD_CHECK_INT(yamd_cmd_from_name("table-move-row-down"), YAMD_CMD_TABLE_MOVE_ROW_DOWN);

    /* Combination parsing and formatting. */
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Shift+K", &hk), 1);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_K);
    YAMD_CHECK_INT(yamd_keymap_format_combo(hk, text, sizeof text), 1);
    YAMD_CHECK_STR(text, "Ctrl+Shift+K");
    YAMD_CHECK_INT(yamd_keymap_parse_combo("shift+ctrl+k", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_format_combo(hk, text, sizeof text), 1);
    YAMD_CHECK_STR(text, "Ctrl+Shift+K");
    YAMD_CHECK_INT(yamd_keymap_parse_combo("  Ctrl + Alt + T  ", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_format_combo(hk, text, sizeof text), 1);
    YAMD_CHECK_STR(text, "Ctrl+Alt+T");
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Alt+Shift+5", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_5);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+/", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_SLASH);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Shift+`", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_GRAVE);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+\\", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_BACKSLASH);
    YAMD_CHECK_INT(yamd_keymap_format_combo(hk, text, sizeof text), 1);
    YAMD_CHECK_STR(text, "Ctrl+\\");
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Shift+Backspace", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_BACKSPACE);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("ctrl+0", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Enter", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_ENTER);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Alt+Up", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_UP);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("F8", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_F8);
    YAMD_CHECK_INT(hk.mods, 0);
    YAMD_CHECK_INT(yamd_keymap_format_combo(hk, text, sizeof text), 1);
    YAMD_CHECK_STR(text, "F8");
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Control+Shift+`", &hk), 1);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_CTRL | YAMD_HOTKEY_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Option+Q", &hk), 1);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_NONE);
    YAMD_CHECK_INT(yamd_keymap_format_combo(hk, text, sizeof text), 1);
    YAMD_CHECK_STR(text, "");
    YAMD_CHECK_INT(yamd_keymap_parse_combo("   ", &hk), 1);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_NONE);
    /* Invalid combinations: bare typing keys, missing key, unknown key. */
    YAMD_CHECK_INT(yamd_keymap_parse_combo("K", &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Enter", &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+", &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Shift", &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Nope", &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+A+B", &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl++K", &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("++", &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+K+Shift", &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Control+Shift+K", &hk), 1);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_CTRL | YAMD_HOTKEY_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_keymap_parse_combo(NULL, &hk), 0);
    YAMD_CHECK_INT(yamd_keymap_format_combo(hk, text, 4), 0);
    YAMD_CHECK_INT(yamd_keymap_format_combo(hk, NULL, 0), 0);

    /* Defaults: no conflicts, lookups and aliases. */
    yamd_keymap_init(&km);
    YAMD_CHECK_INT(yamd_keymap_conflict_count(&km), 0);
    YAMD_CHECK(yamd_keymap_default_binding(YAMD_CMD_SAVE, &def));
    YAMD_CHECK_INT(def.mods, YAMD_HOTKEY_MOD_PRIMARY);
    YAMD_CHECK_INT(def.key, YAMD_HOTKEY_KEY_S);
    YAMD_CHECK(yamd_keymap_default_binding(YAMD_CMD_REDO, &def));
    YAMD_CHECK_INT(def.key, YAMD_HOTKEY_KEY_Z);
    YAMD_CHECK(!yamd_keymap_default_binding(YAMD_CMD_TOGGLE_DARK, &def));
    YAMD_CHECK(yamd_keymap_is_known(&km, YAMD_CMD_SAVE));
    YAMD_CHECK(!yamd_keymap_is_known(&km, YAMD_CMD_TOGGLE_DARK));
    YAMD_CHECK_INT(yamd_keymap_lookup(&km, def), YAMD_CMD_REDO);
    {
        yamd_hotkey y;
        y.mods = YAMD_HOTKEY_MOD_PRIMARY;
        y.key = YAMD_HOTKEY_KEY_Y;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, y), YAMD_CMD_REDO);
        YAMD_CHECK_INT(yamd_keymap_has_hotkey(&km, y), 1);
        YAMD_CHECK_INT(yamd_keymap_command_hotkeys(&km, YAMD_CMD_REDO, list), 2);
        YAMD_CHECK_INT(yamd_keymap_command_hotkeys(&km, YAMD_CMD_SAVE, list), 1);
        YAMD_CHECK_INT(yamd_keymap_command_hotkeys(&km, YAMD_CMD_TOGGLE_DARK, list), 0);
        y.key = YAMD_HOTKEY_KEY_Q;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, y), YAMD_CMD_NONE);
        YAMD_CHECK_INT(yamd_keymap_has_hotkey(&km, y), 0);
    }

    /* Loading overrides with comments, trailing comma, null/empty unbind,
     * unknown names and invalid values ignored. */
    snprintf(text, sizeof text,
             "{\n"
             "  // override a few bindings\n"
             "  \"save\": \"Ctrl+Alt+S\",\n"
             "  \"bold\": \"Ctrl+Alt+B\",\n"
             "  \"undo\": null,\n"
             "  \"copy\": \"\",\n"
             "  \"unknown-command\": \"Ctrl+U\",\n"
             "  \"italic\": \"NotAKey\",\n"
             "  \"link\": 42,\n"
             "  \"redo\": \"Ctrl+Shift+R\",\n"
             "}\n");
    YAMD_CHECK_INT(yamd_keymap_load_text(&km, text, strlen(text)), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_SAVE).key, YAMD_HOTKEY_KEY_S);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_SAVE).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_BOLD).key, YAMD_HOTKEY_KEY_B);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_BOLD).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_UNDO).key, YAMD_HOTKEY_KEY_NONE);
    YAMD_CHECK(yamd_keymap_is_known(&km, YAMD_CMD_UNDO));
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_COPY).key, YAMD_HOTKEY_KEY_NONE);
    {
        yamd_hotkey alt;
        alt.mods = YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT;
        alt.key = YAMD_HOTKEY_KEY_S;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, alt), YAMD_CMD_SAVE);
        alt.key = YAMD_HOTKEY_KEY_X;
        alt.mods = YAMD_HOTKEY_MOD_PRIMARY;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, alt), YAMD_CMD_CUT);
        alt.key = YAMD_HOTKEY_KEY_B;
        alt.mods = YAMD_HOTKEY_MOD_PRIMARY;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, alt), YAMD_CMD_NONE);
        alt.mods = YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, alt), YAMD_CMD_BOLD);
    }
    /* A command with no default binding can be bound too. */
    {
        yamd_hotkey d;
        YAMD_CHECK_INT(yamd_keymap_load_text(&km, "{ \"toggle-dark\": \"Ctrl+Alt+D\" }",
                                              strlen("{ \"toggle-dark\": \"Ctrl+Alt+D\" }")),
                       1);
        YAMD_CHECK(yamd_keymap_is_known(&km, YAMD_CMD_TOGGLE_DARK));
        d.mods = YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT;
        d.key = YAMD_HOTKEY_KEY_D;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, d), YAMD_CMD_TOGGLE_DARK);
    }
    /* Invalid combo kept italic's default; wrong value type kept link's. */
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_ITALIC).key, YAMD_HOTKEY_KEY_I);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_ITALIC).mods, YAMD_HOTKEY_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_LINK).key, YAMD_HOTKEY_KEY_K);
    /* Rebind drops the Redo alias (Ctrl+Y). */
    {
        yamd_hotkey y, r;
        y.mods = YAMD_HOTKEY_MOD_PRIMARY;
        y.key = YAMD_HOTKEY_KEY_Y;
        r = yamd_keymap_binding(&km, YAMD_CMD_REDO);
        YAMD_CHECK_INT(r.key, YAMD_HOTKEY_KEY_R);
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, y), YAMD_CMD_NONE);
        YAMD_CHECK_INT(yamd_keymap_command_hotkeys(&km, YAMD_CMD_REDO, list), 1);
        y.mods = YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT;
        y.key = YAMD_HOTKEY_KEY_Z;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, y), YAMD_CMD_NONE);
        y.key = YAMD_HOTKEY_KEY_R;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, y), YAMD_CMD_REDO);
    }

    /* Conflicts: two and three commands sharing one combination report each
     * other and lookup resolves to the first command id (TC-CMD-004). */
    snprintf(text, sizeof text,
             "{\n  \"bold\": \"Ctrl+Alt+X\",\n  \"italic\": \"Ctrl+Alt+X\",\n"
             "  \"heading-1\": \"Ctrl+Alt+X\"\n}\n");
    yamd_keymap_init(&km);
    YAMD_CHECK_INT(yamd_keymap_load_text(&km, text, strlen(text)), 1);
    YAMD_CHECK_INT(yamd_keymap_conflict_count(&km), 3);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&km, YAMD_CMD_BOLD), YAMD_CMD_ITALIC);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&km, YAMD_CMD_ITALIC), YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&km, YAMD_CMD_HEADING_1), YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&km, YAMD_CMD_SAVE), YAMD_CMD_NONE);
    {
        yamd_hotkey x;
        x.mods = YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT;
        x.key = YAMD_HOTKEY_KEY_X;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, x), YAMD_CMD_BOLD);
    }
    /* Resolving one leaves the other two conflicting. */
    YAMD_CHECK_INT(yamd_keymap_load_text(&km, "{ \"italic\": \"Ctrl+Alt+Y\" }",
                                          strlen("{ \"italic\": \"Ctrl+Alt+Y\" }")), 1);
    YAMD_CHECK_INT(yamd_keymap_conflict_count(&km), 2);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&km, YAMD_CMD_BOLD), YAMD_CMD_HEADING_1);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&km, YAMD_CMD_HEADING_1), YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&km, YAMD_CMD_ITALIC), YAMD_CMD_NONE);

    /* Malformed text is rejected atomically: the map keeps its old values. */
    YAMD_CHECK_INT(yamd_keymap_load_text(&km, "{ \"save\": ", strlen("{ \"save\": ")), 0);
    YAMD_CHECK_INT(yamd_keymap_load_text(&km, "{ \"save\": \"Ctrl+Alt+S\" } trailing",
                                          strlen("{ \"save\": \"Ctrl+Alt+S\" } trailing")), 0);
    YAMD_CHECK_INT(yamd_keymap_load_text(&km, "[]", 2), 0);
    YAMD_CHECK_INT(yamd_keymap_load_text(&km, "{ \"save\": \"Ctrl+Alt+S\", }",
                                          strlen("{ \"save\": \"Ctrl+Alt+S\", }")), 1);
    YAMD_CHECK_INT(yamd_keymap_load_text(&km, "{ \"save\": \"Ctrl+Alt+S\", \"x\": [1,] }",
                                          strlen("{ \"save\": \"Ctrl+Alt+S\", \"x\": [1,] }")),
                   1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_SAVE).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_load_text(NULL, text, 1), 0);

    /* File loading: missing keeps the map, malformed returns 0 untouched. */
    yamd_keymap_init(&fresh);
    YAMD_CHECK_INT(yamd_keymap_load_file(&fresh, kb), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&fresh, YAMD_CMD_SAVE).mods, YAMD_HOTKEY_MOD_PRIMARY);
    YAMD_CHECK_INT(settings_write_text(kb, "{ \"save\": \"Ctrl+Alt+S\" "), 1);
    YAMD_CHECK_INT(yamd_keymap_load_file(&fresh, kb), 0);
    YAMD_CHECK_INT(yamd_keymap_binding(&fresh, YAMD_CMD_SAVE).mods, YAMD_HOTKEY_MOD_PRIMARY);

    /* Save writes only overridden rows (including cleared ones), escapes the
     * backslash key, and reloads to the same bindings. */
    yamd_keymap_init(&km);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Alt+S", &hk), 1);
    yamd_keymap_set(&km, YAMD_CMD_SAVE, hk);
    hk.key = YAMD_HOTKEY_KEY_NONE;
    hk.mods = 0;
    yamd_keymap_set(&km, YAMD_CMD_UNDO, hk);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Alt+\\", &hk), 1);
    yamd_keymap_set(&km, YAMD_CMD_LINK, hk);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Alt+D", &hk), 1);
    yamd_keymap_set(&km, YAMD_CMD_TOGGLE_DARK, hk);
    YAMD_CHECK_INT(yamd_keymap_save_file(&km, kb2), 1);
    {
        FILE *f = fopen(kb2, "rb");
        char saved[1024];
        size_t got = 0;
        YAMD_CHECK(f != NULL);
        if (f) {
            got = fread(saved, 1, sizeof saved - 1, f);
            fclose(f);
            saved[got] = '\0';
            YAMD_CHECK(strstr(saved, "\"save\": \"Ctrl+Alt+S\"") != NULL);
            YAMD_CHECK(strstr(saved, "\"undo\": \"\"") != NULL);
            YAMD_CHECK(strstr(saved, "\"link\": \"Ctrl+Alt+\\\\\"") != NULL);
            YAMD_CHECK(strstr(saved, "\"toggle-dark\": \"Ctrl+Alt+D\"") != NULL);
            YAMD_CHECK(strstr(saved, "\"bold\"") == NULL);
            YAMD_CHECK(strstr(saved, "bindings") != NULL);
        }
    }
    yamd_keymap_init(&fresh);
    YAMD_CHECK_INT(yamd_keymap_load_file(&fresh, kb2), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&fresh, YAMD_CMD_SAVE).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(&fresh, YAMD_CMD_SAVE).key, YAMD_HOTKEY_KEY_S);
    YAMD_CHECK_INT(yamd_keymap_binding(&fresh, YAMD_CMD_UNDO).key, YAMD_HOTKEY_KEY_NONE);
    YAMD_CHECK_INT(yamd_keymap_binding(&fresh, YAMD_CMD_LINK).key, YAMD_HOTKEY_KEY_BACKSLASH);
    YAMD_CHECK_INT(yamd_keymap_binding(&fresh, YAMD_CMD_LINK).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(&fresh, YAMD_CMD_BOLD).key, YAMD_HOTKEY_KEY_B);
    YAMD_CHECK_INT(yamd_keymap_binding(&fresh, YAMD_CMD_TOGGLE_DARK).key, YAMD_HOTKEY_KEY_D);
    YAMD_CHECK_INT(yamd_keymap_conflict_count(&fresh), 0);
    YAMD_CHECK_INT(yamd_keymap_save_file(NULL, kb2), 0);
    YAMD_CHECK_INT(yamd_keymap_save_file(&km, ""), 0);

    /* Path derivation and error paths. */
    YAMD_CHECK_INT(yamd_keymap_path_from_config("C:/cfg/config.jsonc", sub,
                                                sizeof sub),
                   1);
    YAMD_CHECK_STR(sub, "C:/cfg/keybindings.jsonc");
    YAMD_CHECK_INT(yamd_keymap_path_from_config("x/config.jsonc", sub, sizeof sub), 1);
    YAMD_CHECK_STR(sub, "x/keybindings.jsonc");
    {
        char winpath[128], want[160], bs = '\\';
        snprintf(winpath, sizeof winpath, "C:%ccfg%cconfig.jsonc", bs, bs);
        YAMD_CHECK_INT(yamd_keymap_path_from_config(winpath, sub, sizeof sub), 1);
        snprintf(want, sizeof want, "C:%ccfg/keybindings.jsonc", bs);
        YAMD_CHECK_STR(sub, want);
    }
    YAMD_CHECK_INT(yamd_keymap_path_from_config("config.jsonc", sub, sizeof sub), 1);
    YAMD_CHECK_STR(sub, "./keybindings.jsonc");
    YAMD_CHECK_INT(yamd_keymap_path_from_config("/config.jsonc", sub, sizeof sub), 1);
    YAMD_CHECK_STR(sub, "/keybindings.jsonc");
    YAMD_CHECK_INT(yamd_keymap_path_from_config("x/config.jsonc", sub, 5), 0);
    YAMD_CHECK_INT(yamd_keymap_path_from_config("", sub, sizeof sub), 0);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Shift+K", &hk), 1);
    combo = "Ctrl+Shift+K";
    YAMD_CHECK(combo != NULL);
    YAMD_CHECK_INT(yamd_keymap_lookup(&fresh, hk), YAMD_CMD_CODE_BLOCK);
    (void)cmd;
    (void)cfg;

    yamd_test_temp_cleanup(dir);
}

/* TC-CMD-005: every built-in default binding maps to its command in the core
 * map and triggers that command through the real window accelerator path
 * (FR-CMD-001, docs/03 §3.8.1/3.8.2). */
static void case_keymap_defaults(void) {
    /* FR-CMD-001, FR-FIND-002 */
    yamd_app app;
    yamd_ui *ui;
    int cmd, bound = 0;
    yamd_keymap km;
    yamd_hotkey hk;
    char combo[160];

    /* Core map: every default binding formats/parses and looks up to its
     * command; default-bound commands are the documented set. */
    yamd_keymap_init(&km);
    for (cmd = 1; cmd < (int)YAMD_CMD_COUNT; cmd++) {
        if (!yamd_keymap_default_binding((yamd_command)cmd, &hk)) continue;
        bound++;
        YAMD_CHECK(yamd_keymap_is_known(&km, (yamd_command)cmd));
        YAMD_CHECK_INT(yamd_keymap_binding(&km, (yamd_command)cmd).mods, hk.mods);
        YAMD_CHECK_INT(yamd_keymap_binding(&km, (yamd_command)cmd).key, hk.key);
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, hk), cmd);
        YAMD_CHECK_INT(yamd_keymap_format_combo(hk, combo, sizeof combo), 1);
        {
            yamd_hotkey back;
            YAMD_CHECK_INT(yamd_keymap_parse_combo(combo, &back), 1);
            YAMD_CHECK_INT(back.mods, hk.mods);
            YAMD_CHECK_INT(back.key, hk.key);
        }
    }
    YAMD_CHECK(bound >= 36);
    YAMD_CHECK_INT(yamd_keymap_default_binding(YAMD_CMD_TOGGLE_DARK, &hk), 0);
    /* The documented concrete defaults (docs/03 3.8.1/3.8.2), so that a table
     * entry changed together with its own lookup cannot slip through. */
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+S", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_SAVE).key, hk.key);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_SAVE).mods, hk.mods);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+B", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_BOLD).key, hk.key);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_BOLD).mods, hk.mods);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+N", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_NEW).key, hk.key);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_NEW).mods, hk.mods);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Shift+Z", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_REDO).key, hk.key);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_REDO).mods, hk.mods);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+6", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_HEADING_6).key, hk.key);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_HEADING_6).mods, hk.mods);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Shift+K", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_CODE_BLOCK).key, hk.key);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_CODE_BLOCK).mods, hk.mods);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Ctrl+Shift+Backspace", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_TABLE_DELETE_ROW).key, hk.key);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_TABLE_DELETE_ROW).mods, hk.mods);
    YAMD_CHECK_INT(yamd_keymap_parse_combo("Alt+Down", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_TABLE_MOVE_ROW_DOWN).key, hk.key);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_TABLE_MOVE_ROW_DOWN).mods, hk.mods);

    /* Real window: each default combination returns its command. */
    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    yamd_app_start(&app, NULL);
    pref_frame_n(&app, ui, 2);
    for (cmd = 1; cmd < (int)YAMD_CMD_COUNT; cmd++) {
        yamd_shell_command got;
        if (!yamd_keymap_default_binding((yamd_command)cmd, &hk)) continue;
        if (cmd == (int)YAMD_CMD_REDO && 0) continue;
        got = key_cmd(&app, ui, settings_cui_key_from_hotkey(hk.key),
                      settings_cui_mods_from_hotkey(hk.mods));
        if (got != (yamd_shell_command)cmd)
            yamd_test_note("default shortcut for %s returned %d, expected %d",
                           yamd_cmd_name((yamd_command)cmd), (int)got, cmd);
        YAMD_CHECK_INT(got, cmd);
    }
    /* Focus mode and typewriter mode now ship default F8 / F9 / Shift+F9 bindings. */
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_F8, 0), YAMD_CMD_FOCUS_MODE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_F9, 0), YAMD_CMD_TYPEWRITER_MODE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_F9, CUI_MOD_SHIFT), YAMD_CMD_TYPEWRITER_STRICT);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_keymap_typora_coverage(void) {
    /* FR-CMD-001 */
    static const struct { const char *combo; int cmd; } k_expect[] = {
        { "Ctrl+N", YAMD_CMD_NEW }, { "Ctrl+Shift+N", YAMD_CMD_NEW_WINDOW },
        { "Ctrl+O", YAMD_CMD_OPEN }, { "Ctrl+P", YAMD_CMD_QUICK_OPEN },
        { "Ctrl+Shift+T", YAMD_CMD_REOPEN_CLOSED }, { "Ctrl+S", YAMD_CMD_SAVE },
        { "Ctrl+Shift+S", YAMD_CMD_SAVE_AS }, { "Ctrl+,", YAMD_CMD_PREFERENCES },
        { "Ctrl+Shift+C", YAMD_CMD_COPY }, { "Ctrl+Shift+V", YAMD_CMD_PASTE_PLAIN },
        { "Ctrl+L", YAMD_CMD_SELECT_LINE },
        { "Ctrl+Shift+Backspace", YAMD_CMD_TABLE_DELETE_ROW },
        { "Ctrl+E", YAMD_CMD_SELECT_STYLE_RANGE }, { "Ctrl+D", YAMD_CMD_SELECT_WORD },
        { "Ctrl+Shift+D", YAMD_CMD_DELETE_WORD }, { "Ctrl+J", YAMD_CMD_JUMP_TO_SELECTION },
        { "Ctrl+F", YAMD_CMD_FIND }, { "Ctrl+H", YAMD_CMD_REPLACE },
        { "F3", YAMD_CMD_FIND_NEXT }, { "Shift+F3", YAMD_CMD_FIND_PREV },
        { "Ctrl+1", YAMD_CMD_HEADING_1 }, { "Ctrl+2", YAMD_CMD_HEADING_2 },
        { "Ctrl+3", YAMD_CMD_HEADING_3 }, { "Ctrl+4", YAMD_CMD_HEADING_4 },
        { "Ctrl+5", YAMD_CMD_HEADING_5 }, { "Ctrl+6", YAMD_CMD_HEADING_6 },
        { "Ctrl+0", YAMD_CMD_PARAGRAPH },
        { "Ctrl+=", YAMD_CMD_HEADING_PROMOTE }, { "Ctrl+-", YAMD_CMD_HEADING_DEMOTE },
#if defined(__APPLE__)
        { "Cmd+Alt+T", YAMD_CMD_TABLE },
        { "Cmd+Alt+B", YAMD_CMD_MATH_BLOCK }, { "Cmd+Alt+Q", YAMD_CMD_QUOTE },
        { "Cmd+Alt+O", YAMD_CMD_ORDERED_LIST }, { "Cmd+Alt+U", YAMD_CMD_UNORDERED_LIST },
#else
        { "Ctrl+T", YAMD_CMD_TABLE },
        { "Ctrl+Shift+M", YAMD_CMD_MATH_BLOCK }, { "Ctrl+Shift+Q", YAMD_CMD_QUOTE },
        { "Ctrl+Shift+[", YAMD_CMD_ORDERED_LIST }, { "Ctrl+Shift+]", YAMD_CMD_UNORDERED_LIST },
#endif
        { "Ctrl+Shift+K", YAMD_CMD_CODE_BLOCK },
        { "Ctrl+[", YAMD_CMD_INDENT }, { "Ctrl+]", YAMD_CMD_OUTDENT },
        { "Ctrl+B", YAMD_CMD_BOLD }, { "Ctrl+I", YAMD_CMD_ITALIC },
        { "Ctrl+U", YAMD_CMD_UNDERLINE }, { "Ctrl+Shift+`", YAMD_CMD_CODE },
#if defined(__APPLE__)
        { "Control+Shift+`", YAMD_CMD_STRIKE }, { "Cmd+Control+I", YAMD_CMD_IMAGE },
#else
        { "Alt+Shift+5", YAMD_CMD_STRIKE }, { "Ctrl+Shift+I", YAMD_CMD_IMAGE },
#endif
        { "Ctrl+K", YAMD_CMD_LINK }, { "Ctrl+\\", YAMD_CMD_CLEAR_FORMAT },
        { "Ctrl+Shift+L", YAMD_CMD_SIDEBAR_TOGGLE },
        { "Ctrl+Shift+1", YAMD_CMD_SIDEBAR_OUTLINE }, { "Ctrl+Shift+2", YAMD_CMD_SIDEBAR_FILES },
        { "Ctrl+Shift+3", YAMD_CMD_SIDEBAR_TREE }, { "Ctrl+Shift+F", YAMD_CMD_SIDEBAR_SEARCH },
        { "Ctrl+/", YAMD_CMD_SOURCE_MODE }, { "F8", YAMD_CMD_FOCUS_MODE },
        { "F9", YAMD_CMD_TYPEWRITER_MODE },
#if !defined(__APPLE__)
        { "Ctrl+Shift+0", YAMD_CMD_ZOOM_RESET },
        { "Ctrl+Shift+=", YAMD_CMD_ZOOM_IN }, { "Ctrl+Shift+-", YAMD_CMD_ZOOM_OUT }
#endif
    };
    static const char *const k_native[] = {
        "Ctrl+W", "Ctrl+Tab", "Ctrl+Shift+Tab", "Ctrl+Home", "Ctrl+End"
    };
    yamd_keymap km;
    yamd_hotkey hk;
    size_t i;
    yamd_app app;
    yamd_ui *ui;
    char tmp[512];

    yamd_keymap_init(&km);
    YAMD_CHECK_INT(yamd_keymap_conflict_count(&km), 0);
    for (i = 0; i < sizeof k_expect / sizeof k_expect[0]; i++) {
        int ok = yamd_keymap_parse_combo(k_expect[i].combo, &hk);
        if (!ok) yamd_test_note("combo failed to parse: %s", k_expect[i].combo);
        YAMD_CHECK_INT(ok, 1);
        if (!ok) continue;
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, hk), k_expect[i].cmd);
        YAMD_CHECK_INT(yamd_keymap_has_hotkey(&km, hk), 1);
    }
    /* Keys owned by the native tab strip stay unbound; F11 fullscreen is
     * implemented in the platform layer (FR-WYS-006, docs/03 §3.8.3). */
    for (i = 0; i < sizeof k_native / sizeof k_native[0]; i++) {
        YAMD_CHECK_INT(yamd_keymap_parse_combo(k_native[i], &hk), 1);
        YAMD_CHECK_INT(yamd_keymap_lookup(&km, hk), YAMD_CMD_NONE);
    }
    YAMD_CHECK_INT(yamd_keymap_parse_combo("F11", &hk), 1);
    YAMD_CHECK_INT(yamd_keymap_lookup(&km, hk), YAMD_CMD_FULLSCREEN);

    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    tmp[0] = '\0';
    if (yamd_test_temp_dir(tmp, sizeof tmp) == 0)
        snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    app.settings.auto_save_interval = 0;
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_C, CUI_MOD_PRIMARY | CUI_MOD_SHIFT),
                   YAMD_CMD_COPY);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_V, CUI_MOD_PRIMARY | CUI_MOD_SHIFT),
                   YAMD_CMD_PASTE_PLAIN);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    if (tmp[0]) yamd_test_temp_cleanup(tmp);
}

/* TC-CMD-003: rebinding through keybindings.jsonc and through the Preferences
 * Shortcuts page: new keys fire, old keys (including the dropped Redo alias)
 * stop firing, Close/Esc discard, Save persists and applies immediately,
 * conflicts are marked live and resolved, clearing unbinds, and a malformed
 * file falls back to defaults. */
static void case_keymap_rebind_ui(void) {
    /* FR-CMD-002 */
    char dir[1024], cfg[1100], kb[1100], text[2048];
    yamd_app app;
    yamd_ui *ui;
    yamd_keymap km;
    yamd_hotkey hk;
    cui_ctx *ctx;
    const yamd_keymap *live;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(kb, sizeof kb, "%s/keybindings.jsonc", dir);
    YAMD_CHECK_INT(settings_write_text(cfg, "{\n}\n"), 1);
    YAMD_CHECK_INT(settings_write_text(kb,
                                       "{\n"
                                       "  // user overrides\n"
                                       "  \"bold\": \"Ctrl+Alt+V\",\n"
                                       "  \"save\": \"\",\n"
                                       "  \"redo\": \"Ctrl+Shift+R\"\n"
                                       "}\n"),
                   1);
    ui = yamd_ui_create(1000, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    yamd_doc_set_text(&app.doc, "hello world\n", 12);
    pref_frame_n(&app, ui, 2);

    /* The file overrides are live: old keys dead, new keys fire. */
    live = yamd_shell_keymap(&app.shell);
    YAMD_CHECK(live != NULL);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_BOLD).key, YAMD_HOTKEY_KEY_V);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_BOLD).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_SAVE).key, YAMD_HOTKEY_KEY_NONE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY), YAMD_CMD_NONE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_V, CUI_MOD_PRIMARY | CUI_MOD_ALT),
                   YAMD_CMD_BOLD);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_S, CUI_MOD_PRIMARY), YAMD_CMD_NONE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_Z, CUI_MOD_PRIMARY | CUI_MOD_SHIFT),
                   YAMD_CMD_NONE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_Y, CUI_MOD_PRIMARY), YAMD_CMD_NONE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_R, CUI_MOD_PRIMARY | CUI_MOD_SHIFT),
                   YAMD_CMD_REDO);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_N, CUI_MOD_PRIMARY), YAMD_CMD_NEW);
    /* The menu label follows the binding. */
    YAMD_CHECK(app.shell.cmd_shortcut_show[YAMD_CMD_BOLD]);
    YAMD_CHECK_STR(app.shell.cmd_shortcut_label[YAMD_CMD_BOLD], "Ctrl+Alt+V");
    YAMD_CHECK(!app.shell.cmd_shortcut_show[YAMD_CMD_SAVE]);

    /* Open Preferences > Shortcuts: reflects the current map. Rows near the
     * top of the list are on screen, so the recorder clicks land on them. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    pref_page(&app, ui, YAMD_PREF_PAGE_SHORTCUTS);
    YAMD_CHECK(pref_rect(ui, "shortcut-new").w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "shortcut-open").w > 0.0f);
    YAMD_CHECK(pref_rect(ui, "shortcut-save").w > 0.0f);
    YAMD_CHECK_INT(yamd_keymap_binding(&app.shell.preferences_keymap, YAMD_CMD_NEW).mods,
                   YAMD_HOTKEY_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_keymap_binding(&app.shell.preferences_keymap, YAMD_CMD_NEW).key,
                   YAMD_HOTKEY_KEY_N);

    /* Record a new combination for New: the working copy changes immediately,
     * the live map does not until Save. */
    pref_record_combo(&app, ui, "shortcut-new", CUI_KEY_N, CUI_MOD_PRIMARY | CUI_MOD_ALT);
    hk = yamd_keymap_binding(&app.shell.preferences_keymap, YAMD_CMD_NEW);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_N);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_NEW).mods, YAMD_HOTKEY_MOD_PRIMARY);

    /* Record the same combination for Open: both rows are marked in the dialog
     * (TC-CMD-004). */
    pref_record_combo(&app, ui, "shortcut-open", CUI_KEY_N, CUI_MOD_PRIMARY | CUI_MOD_ALT);
    hk = yamd_keymap_binding(&app.shell.preferences_keymap, YAMD_CMD_OPEN);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_N);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&app.shell.preferences_keymap, YAMD_CMD_NEW),
                   YAMD_CMD_OPEN);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&app.shell.preferences_keymap, YAMD_CMD_OPEN),
                   YAMD_CMD_NEW);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_conflicts, 2);

    /* Close discards both recordings; reopening starts from the live map. */
    pref_click(&app, ui, "Close");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_N, CUI_MOD_PRIMARY), YAMD_CMD_NEW);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_N, CUI_MOD_PRIMARY | CUI_MOD_ALT), YAMD_CMD_NONE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_O, CUI_MOD_PRIMARY), YAMD_CMD_OPEN);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    pref_page(&app, ui, YAMD_PREF_PAGE_SHORTCUTS);
    hk = yamd_keymap_binding(&app.shell.preferences_keymap, YAMD_CMD_NEW);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_N);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&app.shell.preferences_keymap, YAMD_CMD_NEW),
                   YAMD_CMD_NONE);

    /* Resolve the conflict by moving Open, then Save: persists the whole
     * working map (including earlier file overrides) and applies live. */
    pref_record_combo(&app, ui, "shortcut-new", CUI_KEY_N, CUI_MOD_PRIMARY | CUI_MOD_ALT);
    pref_record_combo(&app, ui, "shortcut-open", CUI_KEY_P, CUI_MOD_PRIMARY | CUI_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_conflict_partner(&app.shell.preferences_keymap, YAMD_CMD_OPEN),
                   YAMD_CMD_NONE);
    pref_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.preferences_conflicts, 0);
    pref_click(&app, ui, "Save");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.message, "Preferences saved");
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_NEW).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_NEW).key, YAMD_HOTKEY_KEY_N);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_OPEN).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_OPEN).key, YAMD_HOTKEY_KEY_P);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_BOLD).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_SAVE).key, YAMD_HOTKEY_KEY_NONE);
    YAMD_CHECK_INT(yamd_keymap_binding(live, YAMD_CMD_REDO).key, YAMD_HOTKEY_KEY_R);
    YAMD_CHECK_STR(app.shell.cmd_shortcut_label[YAMD_CMD_NEW], "Ctrl+Alt+N");
    YAMD_CHECK_STR(app.shell.cmd_shortcut_label[YAMD_CMD_OPEN], "Ctrl+Alt+P");
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_N, CUI_MOD_PRIMARY), YAMD_CMD_NONE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_N, CUI_MOD_PRIMARY | CUI_MOD_ALT), YAMD_CMD_NEW);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_O, CUI_MOD_PRIMARY), YAMD_CMD_NONE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_P, CUI_MOD_PRIMARY | CUI_MOD_ALT), YAMD_CMD_OPEN);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_V, CUI_MOD_PRIMARY | CUI_MOD_ALT),
                   YAMD_CMD_BOLD);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_R, CUI_MOD_PRIMARY | CUI_MOD_SHIFT),
                   YAMD_CMD_REDO);

    /* keybindings.jsonc now holds the saved overrides and reloads into a
     * fresh map with the same live bindings. */
    yamd_keymap_init(&km);
    YAMD_CHECK_INT(yamd_keymap_load_file(&km, kb), 1);
    hk = yamd_keymap_binding(&km, YAMD_CMD_NEW);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_N);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    hk = yamd_keymap_binding(&km, YAMD_CMD_OPEN);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_P);
    YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_SAVE).key, YAMD_HOTKEY_KEY_NONE);
    hk = yamd_keymap_binding(&km, YAMD_CMD_REDO);
    YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_R);
    YAMD_CHECK_INT(yamd_keymap_conflict_count(&km), 0);
    {
        FILE *f = fopen(kb, "rb");
        YAMD_CHECK(f != NULL);
        if (f) {
            size_t got = fread(text, 1, sizeof text - 1, f);
            fclose(f);
            text[got] = '\0';
            YAMD_CHECK(strstr(text, "\"new\": \"Ctrl+Alt+N\"") != NULL);
            YAMD_CHECK(strstr(text, "\"open\": \"Ctrl+Alt+P\"") != NULL);
            YAMD_CHECK(strstr(text, "\"bold\": \"Ctrl+Alt+V\"") != NULL);
            YAMD_CHECK(strstr(text, "\"save\": \"\"") != NULL);
            YAMD_CHECK(strstr(text, "\"redo\": \"Ctrl+Shift+R\"") != NULL);
            YAMD_CHECK(strstr(text, "\"copy\"") == NULL);
        }
    }

    /* Clear a binding through the recorder (Backspace) and Save: Ctrl+Alt+P
     * stops firing and the file records the empty combination. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    pref_page(&app, ui, YAMD_PREF_PAGE_SHORTCUTS);
    pref_click(&app, ui, "shortcut-open");
    cui_input_key(ctx, CUI_KEY_BACKSPACE, true, 0);
    pref_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_BACKSPACE, false, 0);
    pref_frame(&app, ui);
    YAMD_CHECK_INT(yamd_keymap_binding(&app.shell.preferences_keymap, YAMD_CMD_OPEN).key,
                   YAMD_HOTKEY_KEY_NONE);
    pref_click(&app, ui, "Save");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Preferences saved");
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_P, CUI_MOD_PRIMARY | CUI_MOD_ALT), YAMD_CMD_NONE);
    yamd_keymap_init(&km);
    YAMD_CHECK_INT(yamd_keymap_load_file(&km, kb), 1);
    YAMD_CHECK_INT(yamd_keymap_binding(&km, YAMD_CMD_OPEN).key, YAMD_HOTKEY_KEY_NONE);
    yamd_app_free(&app);

    /* Esc also discards an in-dialog recording. */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    pref_page(&app, ui, YAMD_PREF_PAGE_SHORTCUTS);
    pref_record_combo(&app, ui, "shortcut-new", CUI_KEY_N, CUI_MOD_PRIMARY | CUI_MOD_ALT | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_keymap_binding(&app.shell.preferences_keymap, YAMD_CMD_NEW).mods,
                   YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT | YAMD_HOTKEY_MOD_SHIFT);
    pref_key(&app, ui, CUI_KEY_ESCAPE);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_N, CUI_MOD_PRIMARY), YAMD_CMD_NONE);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_N, CUI_MOD_PRIMARY | CUI_MOD_ALT), YAMD_CMD_NEW);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_N,
                           CUI_MOD_PRIMARY | CUI_MOD_ALT | CUI_MOD_SHIFT),
                   YAMD_CMD_NONE);
    yamd_app_free(&app);

    /* A malformed keybindings.jsonc leaves all defaults in place. */
    YAMD_CHECK_INT(settings_write_text(kb, "{ \"bold\": \"Ctrl+Alt+B\" "), 1);
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    yamd_app_start(&app, NULL);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY), YAMD_CMD_BOLD);
    YAMD_CHECK_INT(key_cmd(&app, ui, CUI_KEY_P, CUI_MOD_PRIMARY | CUI_MOD_ALT), YAMD_CMD_NONE);
    yamd_app_free(&app);

    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FIND-011: auto-pairing (FR-WYS-017): brackets/quotes and Markdown symbols
 * pair when typed into an empty caret, closing characters skip over the next
 * matching character, a selection is wrapped by the matching pair (including
 * = $ ^ in Markdown mode) and stays selected, single-step undo; the two
 * Preferences switches persist in config.jsonc and apply to real typing
 * immediately and across a restart. */
static void case_auto_pair(void) {
    /* FR-WYS-017 */
    static const struct {
        const char *in;
        const char *out;
    } k_brackets[] = {{"(", "()"}, {"[", "[]"}, {"{", "{}"}, {"\"", "\"\""}, {"'", "''"}};
    static const struct {
        const char *in;
        const char *out;
    } k_md[] = {{"*", "**"}, {"~", "~~"}, {"`", "``"}, {"_", "__"}};
    static const struct {
        const char *open;
        const char *wrapped;
    } k_wrap[] = {{"(", "(hello)"}, {"[", "[hello]"}, {"{", "{hello}"}, {"\"", "\"hello\""},
                  {"'", "'hello'"}};
    static const struct {
        const char *open;
        const char *wrapped;
    } k_md_wrap[] = {{"*", "*hello*"}, {"~", "~hello~"}, {"`", "`hello`"}, {"_", "_hello_"},
                     {"=", "=hello="}, {"$", "$hello$"}, {"^", "^hello^"}};
    size_t i;
    yamd_doc doc;
    const char *p;
    size_t slo = 0, shi = 0;

    yamd_doc_init(&doc);
    for (i = 0; i < sizeof k_brackets / sizeof k_brackets[0]; i++) {
        YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, k_brackets[i].in, 1, 1, 0), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), k_brackets[i].out);
        YAMD_CHECK_INT((int)doc.len, 2);
        YAMD_CHECK_INT(doc.caret, 1);
        YAMD_CHECK_INT(doc.anchor, 1);
        YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 1);
        YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
        YAMD_CHECK_INT((int)doc.len, 0);
        YAMD_CHECK_INT(doc.caret, 0);
        /* With brackets off the character is not consumed for any of them. */
        YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, k_brackets[i].in, 1, 0, 0), 0);
        YAMD_CHECK_INT((int)doc.len, 0);
        YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);
    }
    for (i = 0; i < sizeof k_md / sizeof k_md[0]; i++) {
        YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, k_md[i].in, 1, 1, 1), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), k_md[i].out);
        YAMD_CHECK_INT(doc.caret, 1);
        YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
        YAMD_CHECK_INT((int)doc.len, 0);
        YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, k_md[i].in, 1, 1, 0), 0);
        YAMD_CHECK_INT((int)doc.len, 0);
        /* Markdown off still lets brackets pair. */
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "(", 1, 1, 0), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "()");
    }

    /* Typing a closing character next to the same character moves past it. */
    {
        static const struct {
            const char *text;
            size_t caret;
            const char *type;
            size_t after;
        } k_skip[] = {{"()", 1, ")", 2}, {"[]", 1, "]", 2}, {"{}", 1, "}", 2},
                      {"\"\"", 1, "\"", 2}, {"''", 1, "'", 2}, {"**", 1, "*", 2},
                      {"~~", 1, "~", 2}, {"``", 1, "`", 2}, {"__", 1, "_", 2}};
        for (i = 0; i < sizeof k_skip / sizeof k_skip[0]; i++) {
            YAMD_CHECK(yamd_doc_set_text(&doc, k_skip[i].text, strlen(k_skip[i].text)));
            doc.caret = doc.anchor = k_skip[i].caret;
            YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, k_skip[i].type, 1, 1, 1), 1);
            YAMD_CHECK_STR(yamd_doc_text(&doc), k_skip[i].text);
            YAMD_CHECK_INT(doc.caret, k_skip[i].after);
            YAMD_CHECK_INT(doc.anchor, k_skip[i].after);
            YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);
        }
        /* Not a matching next character: not consumed. */
        YAMD_CHECK(yamd_doc_set_text(&doc, "a", 1));
        doc.caret = doc.anchor = 0;
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, ")", 1, 1, 1), 0);
        YAMD_CHECK(yamd_doc_set_text(&doc, "()", 2));
        doc.caret = doc.anchor = 0;
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, ")", 1, 1, 1), 0);
        doc.caret = doc.anchor = 2;
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, ")", 1, 1, 1), 0);
        /* A disabled group neither inserts nor skips. */
        YAMD_CHECK(yamd_doc_set_text(&doc, "**", 2));
        doc.caret = doc.anchor = 1;
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "*", 1, 1, 0), 0);
        YAMD_CHECK_INT(doc.caret, 1);
        YAMD_CHECK(yamd_doc_set_text(&doc, "()", 2));
        doc.caret = doc.anchor = 1;
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, ")", 1, 0, 1), 0);
        YAMD_CHECK_INT(doc.caret, 1);
    }

    /* A selection is wrapped and stays selected inside the pair. */
    for (i = 0; i < sizeof k_wrap / sizeof k_wrap[0]; i++) {
        YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
        doc.anchor = 0;
        doc.caret = 5;
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, k_wrap[i].open, 1, 1, 0), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), k_wrap[i].wrapped);
        YAMD_CHECK_INT(yamd_doc_selection(&doc, &slo, &shi), 1);
        YAMD_CHECK_INT(slo, 1);
        YAMD_CHECK_INT(shi, 6);
        YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "hello");
        YAMD_CHECK_INT(yamd_doc_selection(&doc, &slo, &shi), 1);
        YAMD_CHECK_INT(slo, 0);
        YAMD_CHECK_INT(shi, 5);
        YAMD_CHECK_INT(doc.caret, 5);
        YAMD_CHECK_INT(doc.anchor, 0);
    }
    for (i = 0; i < sizeof k_md_wrap / sizeof k_md_wrap[0]; i++) {
        YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
        doc.anchor = 0;
        doc.caret = 5;
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, k_md_wrap[i].open, 1, 1, 1), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), k_md_wrap[i].wrapped);
        YAMD_CHECK_INT(yamd_doc_selection(&doc, &slo, &shi), 1);
        YAMD_CHECK_INT(slo, 1);
        YAMD_CHECK_INT(shi, 6);
        /* Markdown off: no Markdown wrap, brackets still wrap. */
        YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
        doc.anchor = 0;
        doc.caret = 5;
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, k_md_wrap[i].open, 1, 1, 0), 0);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "hello");
        YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "(", 1, 1, 0), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "(hello)");
    }
    /* Multiline selection wrapped by a backtick. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "ab\ncd", 5));
    doc.anchor = 0;
    doc.caret = 5;
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "`", 1, 1, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "`ab\ncd`");
    YAMD_CHECK_INT(doc.anchor, 1);
    YAMD_CHECK_INT(doc.caret, 6);
    /* Both switches off: a selection is not wrapped. Markdown-only mode
     * wraps with Markdown characters but not with brackets. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
    doc.anchor = 0;
    doc.caret = 5;
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "(", 1, 0, 0), 0);
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "*", 1, 0, 0), 0);
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "=", 1, 0, 0), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello");
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "*", 1, 0, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "*hello*");
    YAMD_CHECK_INT(yamd_doc_selection(&doc, &slo, &shi), 1);
    YAMD_CHECK_INT(slo, 1);
    YAMD_CHECK_INT(shi, 6);
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
    doc.anchor = 0;
    doc.caret = 5;
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "=", 1, 0, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "=hello=");
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
    doc.anchor = 0;
    doc.caret = 5;
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "(", 1, 0, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello");

    /* Wrap-only characters do nothing with an empty caret; closing brackets
     * do not wrap a selection. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    doc.caret = doc.anchor = 0;
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "=", 1, 1, 1), 0);
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "$", 1, 1, 1), 0);
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "^", 1, 1, 1), 0);
    YAMD_CHECK_INT((int)doc.len, 0);
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
    doc.anchor = 0;
    doc.caret = 5;
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, ")", 1, 1, 1), 0);
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
    doc.anchor = 0;
    doc.caret = 5;
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "*", 1, 0, 0), 0);
    /* Non-single-byte input and unknown characters are left to normal insert. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    p = "ab";
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, p, 2, 1, 1), 0);
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, p, 0, 1, 1), 0);
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "\xE4\xB8\xAD", 3, 1, 1), 0);
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, "a", 1, 1, 1), 0);
    YAMD_CHECK_INT(yamd_edit_auto_pair(NULL, "(", 1, 1, 1), 0);
    YAMD_CHECK_INT(yamd_edit_auto_pair(&doc, NULL, 1, 1, 1), 0);
    yamd_doc_free(&doc);

    /* Real window: default settings pair typing; Preferences Editor switches
     * persist to config.jsonc, apply immediately and survive a restart. */
    {
        char dir[1024], cfg[1100];
        yamd_app app;
        yamd_ui *ui;
        yamd_settings loaded;
        YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
        snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
        ui = yamd_ui_create(900, 700, 1.0f);
        YAMD_CHECK(ui != NULL);
        if (ui) {
            YAMD_CHECK_INT(settings_write_text(cfg, "{\n}\n"), 1);
            yamd_app_init(&app);
            do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
            YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
            YAMD_CHECK_INT(app.settings.auto_pair_brackets, 1);
            YAMD_CHECK_INT(app.settings.auto_pair_markdown, 1);
            pref_frame_n(&app, ui, 2);
            yamd_ui_push_text(ui, "(");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "()");
            YAMD_CHECK_INT(app.doc.caret, 1);
            yamd_ui_push_text(ui, ")");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "()");
            YAMD_CHECK_INT(app.doc.caret, 2);
            yamd_ui_push_text(ui, "*");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "()**");
            YAMD_CHECK_INT(app.doc.caret, 3);
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDO), 1);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "()");
            YAMD_CHECK_INT(app.doc.caret, 2);

            /* Open Preferences > Editor: both switches mirrored from settings. */
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
            pref_frame_n(&app, ui, 2);
            pref_page(&app, ui, YAMD_PREF_PAGE_EDITOR);
            YAMD_CHECK(pref_rect_xor(ui, "Auto pair brackets", 0x5D17C002u).w > 0.0f);
            YAMD_CHECK(pref_rect_xor(ui, "Auto pair markdown", 0x5D17C002u).w > 0.0f);
            YAMD_CHECK(app.shell.preferences_auto_pair_brackets);
            YAMD_CHECK(app.shell.preferences_auto_pair_markdown);

            /* Turn brackets off, leave Markdown on, Save: applies now. */
            pref_click_xor(&app, ui, "Auto pair brackets", 0x5D17C002u);
            YAMD_CHECK_FALSE(app.shell.preferences_auto_pair_brackets);
            pref_click(&app, ui, "Save");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(app.message, "Preferences saved");
            YAMD_CHECK_INT(app.settings.auto_pair_brackets, 0);
            YAMD_CHECK_INT(app.settings.auto_pair_markdown, 1);
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            yamd_ui_push_text(ui, "(");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "(");
            YAMD_CHECK_INT(app.doc.caret, 1);
            yamd_ui_push_text(ui, "[");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "([");
            YAMD_CHECK_INT(app.doc.caret, 2);
            yamd_ui_push_text(ui, "*");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "([**");
            YAMD_CHECK_INT(app.doc.caret, 3);
            /* The saved config carries the false flag. */
            YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
            YAMD_CHECK_INT(loaded.auto_pair_brackets, 0);
            YAMD_CHECK_INT(loaded.auto_pair_markdown, 1);

            /* Reopen: brackets back on, Markdown off; Save. */
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
            pref_frame_n(&app, ui, 2);
            pref_page(&app, ui, YAMD_PREF_PAGE_EDITOR);
            YAMD_CHECK_FALSE(app.shell.preferences_auto_pair_brackets);
            YAMD_CHECK(app.shell.preferences_auto_pair_markdown);
            pref_click_xor(&app, ui, "Auto pair brackets", 0x5D17C002u);
            pref_click_xor(&app, ui, "Auto pair markdown", 0x5D17C002u);
            pref_click(&app, ui, "Save");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_INT(app.settings.auto_pair_brackets, 1);
            YAMD_CHECK_INT(app.settings.auto_pair_markdown, 0);
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            yamd_ui_push_text(ui, "(");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "()");
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            yamd_ui_push_text(ui, "*");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "*");
            YAMD_CHECK_INT(app.doc.caret, 1);
            /* Clean the draft so the restart check is not answered by a
             * recovered recovery snapshot instead of the settings file. */
            app.doc.modified = 0;
            yamd_app_free(&app);

            /* Restart: the toggles load from config.jsonc and apply. */
            yamd_app_init(&app);
            do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
            YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
            YAMD_CHECK_INT(app.settings.auto_pair_brackets, 1);
            YAMD_CHECK_INT(app.settings.auto_pair_markdown, 0);
            pref_frame_n(&app, ui, 2);
            yamd_ui_push_text(ui, "[");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "[]");
            yamd_app_free(&app);
        }
        yamd_ui_destroy(ui);
        yamd_test_temp_cleanup(dir);
    }
}

/* TC-WYS-036: smart punctuation (FR-WYS-021). Input-time conversion:
 * straight quotes become curly opening/closing quotes from the preceding
 * character (wrapping a selection, pairing with auto-pair, stepping over a
 * closing curly quote, and leaving escaped quotes literal); -- becomes an en
 * dash, --- an em dash and ... an ellipsis; all conversions are skipped in
 * code/math/diagram/front-matter/HTML blocks and inline code/math/HTML. The
 * Editor switches persist in config.jsonc and apply to real typing (only in
 * the rendered view) immediately and across a restart. */
#define SPC_DQO "\xE2\x80\x9C"
#define SPC_DQC "\xE2\x80\x9D"
#define SPC_SQO "\xE2\x80\x98"
#define SPC_SQC "\xE2\x80\x99"
#define SPC_NDASH "\xE2\x80\x93"
#define SPC_EMDASH "\xE2\x80\x94"
#define SPC_ELL "\xE2\x80\xA6"

static void smart_core_type(yamd_doc *doc, char ch, int flags, int pair_quotes) {
    char t[1];
    t[0] = ch;
    if (!yamd_edit_smart_punct(doc, t, 1, flags, pair_quotes)) {
        if (yamd_doc_insert(doc, t, 1)) doc->anchor = doc->caret;
    }
}

static void smart_push_text(yamd_app *app, yamd_ui *ui, const char *s) {
    size_t i;
    for (i = 0; s[i]; i++) {
        char one[2];
        one[0] = s[i];
        one[1] = '\0';
        yamd_ui_push_text(ui, one);
        pref_frame_n(app, ui, 1);
    }
}

static void case_smart_punct(void) {
    yamd_doc doc;
    size_t slo = 0, shi = 0;
    yamd_md_options mdopts;
    yamd_md_document *md = NULL;

    yamd_doc_init(&doc);
    YAMD_CHECK_INT(yamd_edit_smart_punct(NULL, "\"", 1, 7, 1), 0);
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, NULL, 1, 7, 1), 0);
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 0, 7, 1), 0);
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "ab", 2, 7, 1), 0);
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\xE4\xB8\xAD", 3, 7, 1), 0);
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "x", 1, 7, 1), 0);
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, 0, 1), 0);
    YAMD_CHECK_INT(
        yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_DASHES | YAMD_SMART_ELLIPSIS, 0), 0);
    YAMD_CHECK_INT(
        yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_QUOTES | YAMD_SMART_ELLIPSIS, 1), 0);
    YAMD_CHECK_INT(
        yamd_edit_smart_punct(&doc, ".", 1, YAMD_SMART_QUOTES | YAMD_SMART_DASHES, 1), 0);
    YAMD_CHECK_INT((int)doc.len, 0);
    YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);

    /* Single curly quotes: start of text opens, a word closes, a space or
     * opening punctuation opens; single quotes work the same way. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_DQO);
    YAMD_CHECK_INT(doc.caret, 3);
    YAMD_CHECK_INT(doc.anchor, 3);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_INT((int)doc.len, 0);
    YAMD_CHECK_INT(doc.caret, 0);
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "'", 1, YAMD_SMART_QUOTES, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_SQO);
    YAMD_CHECK_INT(doc.caret, 3);
    {
        static const struct {
            const char *before;
            size_t caret;
            const char *type;
            const char *out;
            size_t after;
        } k_quotes[] = {
            {" ", 1, "\"", " " SPC_DQO, 4},
            {"a", 1, "\"", "a" SPC_DQC, 4},
            {"(", 1, "\"", "(" SPC_DQO, 4},
            {"-", 1, "\"", "-" SPC_DQO, 4},
            {"\xE2\x80\x94", 3, "\"", "\xE2\x80\x94" SPC_DQO, 6},
            {"\xE3\x80\x8C", 3, "\"", "\xE3\x80\x8C" SPC_DQO, 6},
            {"\xE3\x80\x80", 3, "\"", "\xE3\x80\x80" SPC_DQO, 6},
            {"\xC2\xA0", 2, "'", "\xC2\xA0" SPC_SQO, 5},
            {"\n", 1, "'", "\n" SPC_SQO, 4},
            {"don", 3, "'", "don" SPC_SQC, 6},
            {"don", 3, "\"", "don" SPC_DQC, 6},
            {" ", 1, "'", " " SPC_SQO, 4},
        };
        size_t i;
        for (i = 0; i < sizeof k_quotes / sizeof k_quotes[0]; i++) {
            YAMD_CHECK(yamd_doc_set_text(&doc, k_quotes[i].before, strlen(k_quotes[i].before)));
            doc.caret = doc.anchor = k_quotes[i].caret;
            YAMD_CHECK_INT(
                yamd_edit_smart_punct(&doc, k_quotes[i].type, 1, YAMD_SMART_QUOTES, 0), 1);
            YAMD_CHECK_STR(yamd_doc_text(&doc), k_quotes[i].out);
            YAMD_CHECK_INT(doc.caret, k_quotes[i].after);
            YAMD_CHECK_INT(doc.anchor, k_quotes[i].after);
            YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
            YAMD_CHECK_STR(yamd_doc_text(&doc), k_quotes[i].before);
            YAMD_CHECK_INT(doc.caret, k_quotes[i].caret);
        }
    }

    /* With pairing on, an opening quote inserts both curly quotes with the
     * caret between them; a closing quote before the closing curly quote steps
     * over it without an edit. With pairing off it inserts one quote. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_DQO SPC_DQC);
    YAMD_CHECK_INT((int)doc.len, 6);
    YAMD_CHECK_INT(doc.caret, 3);
    YAMD_CHECK_INT(doc.anchor, 3);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_INT((int)doc.len, 0);
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "'", 1, YAMD_SMART_QUOTES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_SQO SPC_SQC);
    YAMD_CHECK_INT(doc.caret, 3);
    YAMD_CHECK(yamd_doc_set_text(&doc, SPC_DQO SPC_DQC, 6));
    doc.caret = doc.anchor = 3;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_DQO SPC_DQC);
    YAMD_CHECK_INT(doc.caret, 6);
    YAMD_CHECK_INT(doc.anchor, 6);
    YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);
    YAMD_CHECK(yamd_doc_set_text(&doc, SPC_DQO "hi" SPC_DQC, 8));
    doc.caret = doc.anchor = 5;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_DQO "hi" SPC_DQC);
    YAMD_CHECK_INT(doc.caret, 8);
    YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);
    YAMD_CHECK(yamd_doc_set_text(&doc, SPC_SQO SPC_SQC, 6));
    doc.caret = doc.anchor = 3;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "'", 1, YAMD_SMART_QUOTES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_SQO SPC_SQC);
    YAMD_CHECK_INT(doc.caret, 6);
    /* Pairing off: the closing quote is inserted instead of skipped. */
    YAMD_CHECK(yamd_doc_set_text(&doc, SPC_DQO SPC_DQC, 6));
    doc.caret = doc.anchor = 3;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_DQO SPC_DQC SPC_DQC);
    YAMD_CHECK_INT(doc.caret, 6);
    /* A closing quote with no curly quote after it is inserted. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "a", 1));
    doc.caret = doc.anchor = 1;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "a" SPC_DQC);
    YAMD_CHECK_INT(doc.caret, 4);
    YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 1);

    /* Escaped quote: inserted straight and consumed even with pairing on. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "\\", 1));
    doc.caret = doc.anchor = 1;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "\\\"");
    YAMD_CHECK_INT((int)doc.len, 2);
    YAMD_CHECK_INT(doc.caret, 2);
    YAMD_CHECK_INT(doc.anchor, 2);
    /* An even number of backslashes does not escape the quote. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "\\\\", 2));
    doc.caret = doc.anchor = 2;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "\\\\" SPC_DQO);
    YAMD_CHECK_INT(doc.caret, 5);

    /* Selection wrapped in curly quotes and kept selected. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
    doc.anchor = 0;
    doc.caret = 5;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_DQO "hello" SPC_DQC);
    YAMD_CHECK_INT(yamd_doc_selection(&doc, &slo, &shi), 1);
    YAMD_CHECK_INT(slo, 3);
    YAMD_CHECK_INT(shi, 8);
    YAMD_CHECK_INT(doc.anchor, 3);
    YAMD_CHECK_INT(doc.caret, 8);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello");
    YAMD_CHECK_INT(yamd_doc_selection(&doc, &slo, &shi), 1);
    YAMD_CHECK_INT(slo, 0);
    YAMD_CHECK_INT(shi, 5);
    YAMD_CHECK_INT(doc.caret, 5);
    YAMD_CHECK_INT(doc.anchor, 0);
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
    doc.anchor = 0;
    doc.caret = 5;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "'", 1, YAMD_SMART_QUOTES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_SQO "hello" SPC_SQC);
    YAMD_CHECK_INT(yamd_doc_selection(&doc, &slo, &shi), 1);
    YAMD_CHECK_INT(slo, 3);
    YAMD_CHECK_INT(shi, 8);
    /* Dashes and dots with a selection are left to the normal insertion. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello", 5));
    doc.anchor = 0;
    doc.caret = 5;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, 7, 1), 0);
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, ".", 1, 7, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello");
    YAMD_CHECK_INT(yamd_doc_selection(&doc, &slo, &shi), 1);
    YAMD_CHECK_INT(slo, 0);
    YAMD_CHECK_INT(shi, 5);

    /* Dashes: -- -> en dash, --- -> em dash (typed through the fallback
     * insertion), escaped dashes and an existing dash run are left alone. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_DASHES, 1), 0);
    YAMD_CHECK(yamd_doc_set_text(&doc, "-", 1));
    doc.caret = doc.anchor = 1;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_DASHES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_NDASH);
    YAMD_CHECK_INT((int)doc.len, 3);
    YAMD_CHECK_INT(doc.caret, 3);
    YAMD_CHECK_INT(doc.anchor, 3);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "-");
    YAMD_CHECK_INT(doc.caret, 1);
    YAMD_CHECK(yamd_doc_set_text(&doc, SPC_NDASH, 3));
    doc.caret = doc.anchor = 3;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_DASHES, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_EMDASH);
    YAMD_CHECK_INT((int)doc.len, 3);
    YAMD_CHECK_INT(doc.caret, 3);
    YAMD_CHECK_INT(doc.anchor, 3);
    YAMD_CHECK(yamd_doc_set_text(&doc, "\\-", 2));
    doc.caret = doc.anchor = 2;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_DASHES, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "\\-");
    YAMD_CHECK_INT(doc.caret, 2);
    YAMD_CHECK(yamd_doc_set_text(&doc, "\\" SPC_NDASH, 4));
    doc.caret = doc.anchor = 4;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_DASHES, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "\\" SPC_NDASH);
    YAMD_CHECK(yamd_doc_set_text(&doc, "--", 2));
    doc.caret = doc.anchor = 2;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_DASHES, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "--");
    YAMD_CHECK(yamd_doc_set_text(&doc, "---", 3));
    doc.caret = doc.anchor = 3;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_DASHES, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "---");
    YAMD_CHECK(yamd_doc_set_text(&doc, "-", 1));
    doc.caret = doc.anchor = 1;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_QUOTES | YAMD_SMART_ELLIPSIS, 1),
                   0);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    smart_core_type(&doc, '-', YAMD_SMART_DASHES, 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "-");
    doc.anchor = doc.caret;
    smart_core_type(&doc, '-', YAMD_SMART_DASHES, 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_NDASH);
    YAMD_CHECK_INT(doc.caret, 3);
    doc.anchor = doc.caret;
    smart_core_type(&doc, '-', YAMD_SMART_DASHES, 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_EMDASH);
    YAMD_CHECK_INT(doc.caret, 3);

    /* Ellipsis: three typed dots become one ellipsis; fewer dots, a fourth
     * dot, an escaped run and the dashes-only flag leave it alone. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "..", 2));
    doc.caret = doc.anchor = 2;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, ".", 1, YAMD_SMART_ELLIPSIS, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_ELL);
    YAMD_CHECK_INT((int)doc.len, 3);
    YAMD_CHECK_INT(doc.caret, 3);
    YAMD_CHECK_INT(doc.anchor, 3);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "..");
    YAMD_CHECK_INT(doc.caret, 2);
    YAMD_CHECK(yamd_doc_set_text(&doc, ".", 1));
    doc.caret = doc.anchor = 1;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, ".", 1, YAMD_SMART_ELLIPSIS, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), ".");
    YAMD_CHECK(yamd_doc_set_text(&doc, "...", 3));
    doc.caret = doc.anchor = 3;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, ".", 1, YAMD_SMART_ELLIPSIS, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "...");
    YAMD_CHECK(yamd_doc_set_text(&doc, "\\..", 3));
    doc.caret = doc.anchor = 3;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, ".", 1, YAMD_SMART_ELLIPSIS, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "\\..");
    YAMD_CHECK(yamd_doc_set_text(&doc, "..", 2));
    doc.caret = doc.anchor = 2;
    YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, ".", 1, YAMD_SMART_DASHES, 1), 0);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    smart_core_type(&doc, '.', YAMD_SMART_ELLIPSIS, 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), ".");
    doc.anchor = doc.caret;
    smart_core_type(&doc, '.', YAMD_SMART_ELLIPSIS, 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "..");
    doc.anchor = doc.caret;
    smart_core_type(&doc, '.', YAMD_SMART_ELLIPSIS, 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), SPC_ELL);
    YAMD_CHECK_INT(doc.caret, 3);

    /* Code, math, diagram, front matter, raw HTML and inline code/math/HTML
     * keep ASCII punctuation; the boundary after an inline code span is normal
     * paragraph text again. */
    {
        static const struct {
            const char *text;
            size_t caret;
            int pair_quotes;
        } k_blocked[] = {
            {"```\n\n```\n", 4, 1},          {"```\nab\n```\n", 5, 1},
            {"$$\nx\n$$\n", 4, 0},           {"```mermaid\nx\n```\n", 12, 0},
            {"---\ntitle: x\n---\n", 12, 1}, {"<div>\nx\n</div>\n", 7, 1},
            {"`x`", 2, 1},                   {"$x$", 2, 0},
            {"a <span>b</span>", 3, 1},
        };
        size_t i;
        for (i = 0; i < sizeof k_blocked / sizeof k_blocked[0]; i++) {
            YAMD_CHECK(yamd_doc_set_text(&doc, k_blocked[i].text, strlen(k_blocked[i].text)));
            doc.caret = doc.anchor = k_blocked[i].caret;
            YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES,
                                                 k_blocked[i].pair_quotes),
                           0);
            YAMD_CHECK_STR(yamd_doc_text(&doc), k_blocked[i].text);
            YAMD_CHECK_INT(doc.caret, k_blocked[i].caret);
            YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);
            /* Dashes are blocked there too (declarative check of the same path). */
            YAMD_CHECK(yamd_doc_set_text(&doc, k_blocked[i].text, strlen(k_blocked[i].text)));
            doc.caret = doc.anchor = k_blocked[i].caret;
            YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "-", 1, YAMD_SMART_DASHES, 0), 0);
        }
        YAMD_CHECK(yamd_doc_set_text(&doc, "`x`", 3));
        doc.caret = doc.anchor = 3;
        YAMD_CHECK_INT(yamd_edit_smart_punct(&doc, "\"", 1, YAMD_SMART_QUOTES, 0), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "`x`" SPC_DQO);
        YAMD_CHECK_INT(doc.caret, 6);
    }
    /* The caller-provided parse is used for the same block decisions. */
    {
        const char *src = "`x`";
        YAMD_CHECK(yamd_doc_set_text(&doc, src, 3));
        doc.caret = doc.anchor = 2;
        yamd_md_options_typora(&mdopts);
        mdopts.defer_inlines = 1;
        md = yamd_md_parse(src, 3, &mdopts);
        YAMD_CHECK(md != NULL);
        if (md) {
            YAMD_CHECK_INT(yamd_edit_smart_punct_md(&doc, "\"", 1, YAMD_SMART_QUOTES, 1, md), 0);
            yamd_doc_free(&doc);
            yamd_doc_init(&doc);
            YAMD_CHECK(yamd_doc_set_text(&doc, src, 3));
            doc.caret = doc.anchor = 3;
            YAMD_CHECK_INT(yamd_edit_smart_punct_md(&doc, "\"", 1, YAMD_SMART_QUOTES, 1, md), 1);
            YAMD_CHECK_STR(yamd_doc_text(&doc), "`x`" SPC_DQO SPC_DQC);
            YAMD_CHECK_INT(doc.caret, 6);
            yamd_md_free(md);
            md = NULL;
        }
    }
    yamd_doc_free(&doc);

    /* Real window: defaults keep ASCII; Editor switches persist to
     * config.jsonc and apply immediately in the rendered view (not the source
     * view), then survive a restart. */
    {
        char dir[1024], cfg[1100];
        yamd_app app;
        yamd_ui *ui;
        yamd_settings loaded;
        YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
        snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
        ui = yamd_ui_create(900, 720, 1.0f);
        YAMD_CHECK(ui != NULL);
        if (ui) {
            YAMD_CHECK_INT(settings_write_text(cfg, "{\n}\n"), 1);
            yamd_app_init(&app);
            do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
            YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
            YAMD_CHECK_INT(app.settings.smart_quotes, 0);
            YAMD_CHECK_INT(app.settings.smart_dashes, 0);
            pref_frame_n(&app, ui, 2);
            /* Default off: auto pair still gives straight quotes; dashes stay. */
            smart_push_text(&app, ui, "\"");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "\"\"");
            YAMD_CHECK_INT(app.doc.caret, 1);
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "--");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "--");

            /* Open Preferences > Editor: both switches mirrored, off. */
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
            pref_frame_n(&app, ui, 2);
            pref_page(&app, ui, YAMD_PREF_PAGE_EDITOR);
            YAMD_CHECK(pref_rect_xor(ui, "Smart quotes", 0x5D17C002u).w > 0.0f);
            YAMD_CHECK(pref_rect_xor(ui, "Smart dashes", 0x5D17C002u).w > 0.0f);
            YAMD_CHECK_FALSE(app.shell.preferences_smart_quotes);
            YAMD_CHECK_FALSE(app.shell.preferences_smart_dashes);
            /* Turning one switch on leaves the other one alone; Save keeps
             * the asymmetric pair (quotes on, dashes off). */
            pref_click_xor(&app, ui, "Smart quotes", 0x5D17C002u);
            YAMD_CHECK(app.shell.preferences_smart_quotes);
            YAMD_CHECK_FALSE(app.shell.preferences_smart_dashes);
            pref_click(&app, ui, "Save");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_STR(app.message, "Preferences saved");
            YAMD_CHECK_INT(app.settings.smart_quotes, 1);
            YAMD_CHECK_INT(app.settings.smart_dashes, 0);
            YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
            YAMD_CHECK_INT(loaded.smart_quotes, 1);
            YAMD_CHECK_INT(loaded.smart_dashes, 0);
            /* Only quotes are converted while dashes are off. */
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "\"");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), SPC_DQO SPC_DQC);
            YAMD_CHECK_INT(app.doc.caret, 3);
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "--");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "--");
            /* Reopen, turn dashes on too, Save: both switches are independent
             * and now on. */
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
            pref_frame_n(&app, ui, 2);
            pref_page(&app, ui, YAMD_PREF_PAGE_EDITOR);
            YAMD_CHECK(app.shell.preferences_smart_quotes);
            YAMD_CHECK_FALSE(app.shell.preferences_smart_dashes);
            pref_click_xor(&app, ui, "Smart dashes", 0x5D17C002u);
            YAMD_CHECK(app.shell.preferences_smart_dashes);
            pref_click(&app, ui, "Save");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_INT(app.settings.smart_quotes, 1);
            YAMD_CHECK_INT(app.settings.smart_dashes, 1);
            YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
            YAMD_CHECK_INT(loaded.smart_quotes, 1);
            YAMD_CHECK_INT(loaded.smart_dashes, 1);

            /* Rendered view typing: paired curly quotes, skip over the closer,
             * en/em dash and ellipsis. */
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "\"");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), SPC_DQO SPC_DQC);
            YAMD_CHECK_INT(app.doc.caret, 3);
            YAMD_CHECK_INT(app.doc.anchor, 3);
            smart_push_text(&app, ui, "hi\"");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), SPC_DQO "hi" SPC_DQC);
            YAMD_CHECK_INT(app.doc.caret, 8);
            YAMD_CHECK_INT(app.doc.anchor, 8);
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "--");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), SPC_NDASH);
            YAMD_CHECK_INT(app.doc.caret, 3);
            smart_push_text(&app, ui, "-");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), SPC_EMDASH);
            YAMD_CHECK_INT(app.doc.caret, 3);
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "...");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), SPC_ELL);
            YAMD_CHECK_INT(app.doc.caret, 3);
            /* Escaped quote stays straight and is not auto-paired. */
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "\\\"");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "\\\"");
            YAMD_CHECK_INT(app.doc.caret, 2);
            /* Code block: smart punctuation stays out, auto pair does not touch - */
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "```\n\n```\n", 9));
            app.doc.caret = app.doc.anchor = 4;
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "--");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```\n--\n```\n");
            YAMD_CHECK_INT(app.doc.caret, 6);
            /* Source view: no input conversion (plain -- stays ASCII). */
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            app.shell.render = 0;
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "--");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "--");
            app.shell.render = 1;
            pref_frame_n(&app, ui, 2);

            /* Clean the draft so the restart check is not answered by a
             * recovered recovery snapshot instead of the settings file. */
            app.doc.modified = 0;
            yamd_app_free(&app);

            /* Restart: both toggles load from config.jsonc and apply. */
            yamd_app_init(&app);
            do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
            YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
            YAMD_CHECK_INT(app.settings.smart_quotes, 1);
            YAMD_CHECK_INT(app.settings.smart_dashes, 1);
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "--");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), SPC_NDASH);

            /* Turn both off in Preferences and Save: typing is ASCII again. */
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
            pref_frame_n(&app, ui, 2);
            pref_page(&app, ui, YAMD_PREF_PAGE_EDITOR);
            YAMD_CHECK(app.shell.preferences_smart_quotes);
            YAMD_CHECK(app.shell.preferences_smart_dashes);
            pref_click_xor(&app, ui, "Smart quotes", 0x5D17C002u);
            pref_click_xor(&app, ui, "Smart dashes", 0x5D17C002u);
            pref_click(&app, ui, "Save");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_INT(app.settings.smart_quotes, 0);
            YAMD_CHECK_INT(app.settings.smart_dashes, 0);
            YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
            YAMD_CHECK_INT(loaded.smart_quotes, 0);
            YAMD_CHECK_INT(loaded.smart_dashes, 0);
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "\"");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "\"\"");
            YAMD_CHECK_INT(app.doc.caret, 1);
            YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
            pref_frame_n(&app, ui, 1);
            smart_push_text(&app, ui, "--");
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "--");
            app.doc.modified = 0;
            yamd_app_free(&app);

            /* Asymmetric settings: the two switches and prefilled fields stay
             * independent through open and Save. */
            YAMD_CHECK_INT(settings_write_text(
                               cfg, "{ \"smart_quotes\": true, \"smart_dashes\": false }\n"),
                           1);
            yamd_app_init(&app);
            do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
            YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
            YAMD_CHECK_INT(app.settings.smart_quotes, 1);
            YAMD_CHECK_INT(app.settings.smart_dashes, 0);
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
            pref_frame_n(&app, ui, 2);
            pref_page(&app, ui, YAMD_PREF_PAGE_EDITOR);
            YAMD_CHECK(app.shell.preferences_smart_quotes);
            YAMD_CHECK_FALSE(app.shell.preferences_smart_dashes);
            /* Toggle the dashes switch only and Save: quotes stays true, dashes
             * becomes true without swapping the two fields. */
            pref_click_xor(&app, ui, "Smart dashes", 0x5D17C002u);
            pref_click(&app, ui, "Save");
            pref_frame_n(&app, ui, 2);
            YAMD_CHECK_INT(app.settings.smart_quotes, 1);
            YAMD_CHECK_INT(app.settings.smart_dashes, 1);
            YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
            YAMD_CHECK_INT(loaded.smart_quotes, 1);
            YAMD_CHECK_INT(loaded.smart_dashes, 1);
            app.doc.modified = 0;
            yamd_app_free(&app);
        }
        yamd_ui_destroy(ui);
        yamd_test_temp_cleanup(dir);
    }
}

/* ---- Preferences scrolling body and dialog fit (TC-PREF-004) ---- */

static cui_rect pref_panel_rect(yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_id dlg = cui_make_id(ctx, "Preferences") ^ 0xD1A106u;
    return cui_get_rect(ctx, dlg ^ 0x9A4Eu);
}

static cui_rect pref_export_row_rect(yamd_ui *ui, int fmt, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Preferences") ^ 0xD1A106u));
    cui_push_id(ctx, "preferences");
    cui_push_id_int(ctx, fmt);
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static unsigned int pref_pixel(const unsigned char *rgba, int width, int x, int y) {
    const unsigned char *p = rgba + ((size_t)y * (size_t)width + (size_t)x) * 4u;
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) |
           ((unsigned int)p[3] << 24);
}

/* Pixels in the body's right scrollbar gutter that differ from the panel
 * surface: a visible scrollbar thumb (or hover feedback) counts. */
static int pref_bar_pixels(const unsigned char *rgba, int width, cui_rect body,
                           unsigned int bg) {
    int br = (int)(bg & 255u), bgc = (int)((bg >> 8) & 255u), bb = (int)((bg >> 16) & 255u);
    int x, y, n = 0;
    int x0 = (int)(body.x + body.w - 9.0f), x1 = (int)(body.x + body.w - 2.0f);
    int y0 = (int)(body.y + 2.0f), y1 = (int)(body.y + body.h - 2.0f);
    for (y = y0; y < y1; y++) {
        for (x = x0; x <= x1; x++) {
            unsigned int px = pref_pixel(rgba, width, x, y);
            int dr = (int)(px & 255u) - br, dg = (int)((px >> 8) & 255u) - bgc;
            int db = (int)((px >> 16) & 255u) - bb;
            if (abs(dr) + abs(dg) + abs(db) > 24) n++;
        }
    }
    return n;
}

static void pref_wheel_scroll(yamd_app *app, yamd_ui *ui, cui_rect body, float dy) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, body.x + body.w - 4.0f, body.y + body.h * 0.5f);
    pref_frame_n(app, ui, 2);
    cui_input_scroll(ctx, 0.0f, dy);
    pref_frame_n(app, ui, 36);
}

/* TC-PREF-004: Preferences scrollable body (FR-PREF-001/010, docs/03 §3.8):
 * the dialog never grows past the window nor pushes its footer out of the
 * panel; every page shares one fixed body height so switching pages does not
 * resize or jump the dialog; the left navigation column sits beside the body; page content taller than the body scrolls in a
 * body viewport with a scrollbar that stays visible while content overflows,
 * short pages show no scrollbar, the Image page's bottom field and the
 * Export page's last menu row are reached by wheel scrolling and stay
 * clickable, and changing pages resets the scroll to the top. */
static void case_pref_scroll_body(void) {
    yamd_ui *ui = yamd_ui_create(800, 520, 1.0f);
    yamd_app app;
    cui_rect panel, nav, body, content, close_r, save_r, r;
    cui_rect gen_panel, gen_body;
    unsigned char *fb;
    unsigned int bg;
    int bar, max_body_h;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    fb = (unsigned char *)malloc(800u * 520u * 4u);
    YAMD_CHECK(fb != NULL);
    if (!fb) {
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        return;
    }
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 6);

    /* 1. General: left navigation column beside the body, fixed body height
     * (no compact-to-content shrink), fits the window budget, content fits
     * without a scrollbar. */
    panel = pref_panel_rect(ui);
    nav = pref_rect(ui, "preferences-nav");
    body = pref_rect(ui, "preferences-body");
    content = pref_rect(ui, "preferences-body-content");
    close_r = pref_rect(ui, "Close");
    save_r = pref_rect(ui, "Save");
    gen_panel = panel;
    gen_body = body;
    max_body_h = (int)(520.0f - 48.0f - 148.0f);
    YAMD_CHECK(panel.w > 730.0f && panel.w <= 768.5f); /* clamped to the viewport */
    YAMD_CHECK(panel.x >= 0.0f && panel.y >= 0.0f && panel.x + panel.w <= 800.5f &&
               panel.y + panel.h <= 496.5f);
    YAMD_CHECK(nav.w > 100.0f && nav.w < 200.0f);
    YAMD_CHECK(nav.x >= panel.x + 23.5f && nav.x + nav.w <= panel.x + panel.w - 23.5f);
    YAMD_CHECK(body.x >= nav.x + nav.w + 20.0f);
    YAMD_CHECK(body.x + body.w <= panel.x + panel.w - 23.5f);
    YAMD_CHECK(body.y >= nav.y - 0.5f && body.y <= nav.y + 0.5f);
    YAMD_CHECK(body.w > 0.0f && body.h > 40.0f);
    YAMD_CHECK(body.h <= (float)max_body_h + 1.0f); /* capped to the window budget */
    YAMD_CHECK(body.h > (float)max_body_h - 1.5f);  /* fixed, not shrunk to content */
    YAMD_CHECK(content.h > 0.0f && content.h <= body.h + 1.0f);
    YAMD_CHECK(close_r.y + close_r.h <= panel.y + panel.h - 23.0f);
    YAMD_CHECK(save_r.y + save_r.h <= panel.y + panel.h - 23.0f);
    YAMD_CHECK(close_r.y >= body.y + body.h - 0.5f);
    memset(fb, 0, 800u * 520u * 4u);
    yamd_ui_render(ui, fb, 800, 520);
    bg = pref_pixel(fb, 800, (int)(panel.x + 8.0f), (int)(panel.y + panel.h * 0.5f));
    bar = pref_bar_pixels(fb, 800, body, bg);
    YAMD_CHECK_INT(bar, 0);

    /* 2. Image: tall page -> body capped to the window budget, footer inside
     * the panel, scrollbar visible at rest; the bottom field is off-screen
     * until scrolled, then reachable and editable. */
    pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    pref_frame_n(&app, ui, 6);
    panel = pref_panel_rect(ui);
    body = pref_rect(ui, "preferences-body");
    content = pref_rect(ui, "preferences-body-content");
    close_r = pref_rect(ui, "Close");
    save_r = pref_rect(ui, "Save");
    max_body_h = (int)(520.0f - 48.0f - 148.0f);
    /* Switching pages must not resize or move the dialog: same panel and
     * body height as the General page. */
    YAMD_CHECK(panel.y > gen_panel.y - 0.5f && panel.y < gen_panel.y + 0.5f);
    YAMD_CHECK(panel.h > gen_panel.h - 0.5f && panel.h < gen_panel.h + 0.5f);
    YAMD_CHECK(body.y > gen_body.y - 0.5f && body.y < gen_body.y + 0.5f);
    YAMD_CHECK(body.h > gen_body.h - 0.5f && body.h < gen_body.h + 0.5f);
    YAMD_CHECK(panel.y >= 0.0f && panel.y + panel.h <= 496.5f);
    YAMD_CHECK(close_r.y + close_r.h <= panel.y + panel.h - 23.0f);
    YAMD_CHECK(save_r.y + save_r.h <= panel.y + panel.h - 23.0f);
    YAMD_CHECK(close_r.y >= body.y + body.h - 0.5f);
    YAMD_CHECK(body.h > 0.0f && body.h <= (float)max_body_h + 1.0f);
    YAMD_CHECK(content.h > body.h + 20.0f);
    /* Full-width fields stop short of the scrollbar gutter. */
    r = pref_rect(ui, "insert-rule");
    YAMD_CHECK(r.w > 0.0f && r.x + r.w <= body.x + body.w - 9.0f);
    memset(fb, 0, 800u * 520u * 4u);
    yamd_ui_render(ui, fb, 800, 520);
    bg = pref_pixel(fb, 800, (int)(panel.x + 8.0f), (int)(panel.y + panel.h * 0.5f));
    bar = pref_bar_pixels(fb, 800, body, bg);
    YAMD_CHECK(bar > 30);
    r = pref_rect(ui, "upload-command");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    YAMD_CHECK(r.y > body.y + body.h - 1.0f);
    pref_wheel_scroll(&app, ui, body, -20.0f);
    r = pref_rect(ui, "upload-command");
    YAMD_CHECK(r.y >= body.y - 0.5f && r.y + r.h <= body.y + body.h + 0.5f);
    content = pref_rect(ui, "preferences-body-content");
    YAMD_CHECK(content.y < body.y - 50.0f);
    /* The bar is still drawn after scrolling stopped (no hover needed). */
    memset(fb, 0, 800u * 520u * 4u);
    yamd_ui_render(ui, fb, 800, 520);
    bar = pref_bar_pixels(fb, 800, body, bg);
    YAMD_CHECK(bar > 30);
    pref_replace(&app, ui, "upload-command", "scroll-upload --go");
    YAMD_CHECK_STR(app.shell.preferences_upload_command, "scroll-upload --go");
    /* Changing page and coming back resets the body scroll to the top. */
    pref_page(&app, ui, YAMD_PREF_PAGE_GENERAL);
    pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    pref_frame_n(&app, ui, 30);
    body = pref_rect(ui, "preferences-body");
    r = pref_rect(ui, "upload-command");
    YAMD_CHECK(r.y > body.y + body.h - 1.0f);

    /* 3. Export: tall page (fields + nine menu rows) scrolls as a whole;
     * the last row is off-screen at first, comes into view after scrolling
     * and its Up button reorders the menu. */
    pref_page(&app, ui, YAMD_PREF_PAGE_EXPORT);
    pref_frame_n(&app, ui, 6);
    panel = pref_panel_rect(ui);
    body = pref_rect(ui, "preferences-body");
    content = pref_rect(ui, "preferences-body-content");
    close_r = pref_rect(ui, "Close");
    save_r = pref_rect(ui, "Save");
    YAMD_CHECK(panel.h > gen_panel.h - 0.5f && panel.h < gen_panel.h + 0.5f);
    YAMD_CHECK(body.h > gen_body.h - 0.5f && body.h < gen_body.h + 0.5f);
    YAMD_CHECK(panel.y + panel.h <= 496.5f);
    YAMD_CHECK(close_r.y + close_r.h <= panel.y + panel.h - 23.0f);
    YAMD_CHECK(save_r.y + save_r.h <= panel.y + panel.h - 23.0f);
    YAMD_CHECK(content.h > body.h + 20.0f);
    r = pref_rect(ui, "export-dir");
    YAMD_CHECK(r.w > 0.0f && r.x + r.w <= body.x + body.w - 9.0f);
    memset(fb, 0, 800u * 520u * 4u);
    yamd_ui_render(ui, fb, 800, 520);
    bg = pref_pixel(fb, 800, (int)(panel.x + 8.0f), (int)(panel.y + panel.h * 0.5f));
    bar = pref_bar_pixels(fb, 800, body, bg);
    YAMD_CHECK(bar > 30);
    r = pref_export_row_rect(ui, YAMD_EXPORT_MEDIAWIKI, "Up");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    YAMD_CHECK(r.y > body.y + body.h - 1.0f);
    pref_wheel_scroll(&app, ui, body, -50.0f);
    r = pref_export_row_rect(ui, YAMD_EXPORT_MEDIAWIKI, "Up");
    YAMD_CHECK(r.y >= body.y - 0.5f && r.y + r.h <= body.y + body.h + 0.5f);
    pref_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_export_menu.order[7], YAMD_EXPORT_MEDIAWIKI);
    YAMD_CHECK_INT(app.shell.preferences_export_menu.order[8], YAMD_EXPORT_LATEX);
    /* Switching between two tall pages also starts the new page at the top. */
    pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    pref_frame_n(&app, ui, 30);
    body = pref_rect(ui, "preferences-body");
    r = pref_rect(ui, "upload-command");
    YAMD_CHECK(r.y > body.y + body.h - 1.0f);

    pref_click(&app, ui, "Close");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    free(fb);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-I18N-001: interface language registry, built-in Simplified Chinese table,
 * fallback to English for missing strings, language packs under
 * <config dir>/lang/<id>.json (BOM, unicode escapes, unknown fields, invalid
 * entries and duplicate ids skipped) and ui_language config read/write. */
static void case_i18n_language_packs(void) {
    /* FR-PREF-003 */
    char dir[1024], lang[1100], cfg[1100], cfg2[1100], path[1300];
    char clean[YAMD_UI_LANGUAGE_MAX], raw[64], old_lang[128];
    const char *old_lang_p = getenv("YAMD_LANG");
    const char *sys;
    yamd_settings s;

    if (old_lang_p) do { char *dst_p = old_lang; size_t mn = strlen(old_lang_p); if (mn >= sizeof old_lang) mn = sizeof old_lang - 1; memcpy(dst_p, old_lang_p, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(lang, sizeof lang, "%s/lang", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(cfg2, sizeof cfg2, "%s/saved.jsonc", dir);
    YAMD_CHECK(settings_mkdir(lang));

    yamd_i18n_init();
    YAMD_CHECK_INT(yamd_i18n_language_count(), 2);
    YAMD_CHECK_STR(yamd_i18n_language_id(0), "en");
    YAMD_CHECK_STR(yamd_i18n_language_name(0), "English");
    YAMD_CHECK_STR(yamd_i18n_language_id(1), "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_language_name(1), "简体中文");
    YAMD_CHECK_STR(yamd_i18n_language(), "en");
    YAMD_CHECK(yamd_i18n_language_id(-1) == NULL);
    YAMD_CHECK(yamd_i18n_language_name(2) == NULL);
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "File");
    YAMD_CHECK_INT(yamd_i18n_find_language("zh-CN"), 1);
    YAMD_CHECK_INT(yamd_i18n_find_language("fr"), -1);
    YAMD_CHECK_INT(yamd_i18n_find_language(NULL), -1);
    YAMD_CHECK_INT(yamd_i18n_has_language("zh-CN"), 1);
    YAMD_CHECK_INT(yamd_i18n_has_language("fr"), 0);
    YAMD_CHECK_INT(yamd_i18n_set_language("fr"), 0);
    YAMD_CHECK_STR(yamd_i18n_language(), "en");

    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    YAMD_CHECK_STR(yamd_i18n_language(), "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "文件");
    YAMD_CHECK_STR(yamd_i18n_tr("Edit"), "编辑");
    YAMD_CHECK_STR(yamd_i18n_tr("Preferences"), "偏好设置");
    YAMD_CHECK_STR(yamd_i18n_tr("Save"), "保存");
    YAMD_CHECK_STR(yamd_i18n_tr("Export PDF"), "导出 PDF");
    YAMD_CHECK_STR(yamd_i18n_tr("Ln %d, Col %d"), "第 %d 行，第 %d 列");
    YAMD_CHECK_STR(yamd_i18n_tr("words: %zu, chars: %zu"), "词数：%zu，字符数：%zu");
    YAMD_CHECK_STR(yamd_i18n_tr("Bold"), "粗体");
    YAMD_CHECK_STR(yamd_i18n_tr("View"), "视图");
    YAMD_CHECK_STR(yamd_i18n_tr("Help"), "帮助");
    YAMD_CHECK_STR(yamd_i18n_tr("Search"), "搜索");
    YAMD_CHECK_STR(yamd_i18n_tr("Body font"), "正文字体");
    YAMD_CHECK_STR(yamd_i18n_tr("System default"), "系统默认");
    YAMD_CHECK_STR(yamd_i18n_tr("Enable spell checking"), "启用拼写检查");
    YAMD_CHECK_STR(yamd_i18n_tr("Hunspell dictionary (.dic)"), "Hunspell 词典（.dic）");
    YAMD_CHECK_STR(yamd_i18n_tr("Choose dictionary..."), "选择词典...");
    YAMD_CHECK_STR(yamd_i18n_tr("No dictionary selected yet."), "尚未选择词典。");
    YAMD_CHECK_STR(yamd_i18n_tr("Choose spelling dictionary"), "选择拼写词典");
    YAMD_CHECK_STR(yamd_i18n_tr("Hunspell dictionary"), "Hunspell 词典");
    YAMD_CHECK_STR(yamd_i18n_tr("Dictionary not found"), "未找到词典");
    YAMD_CHECK_STR(yamd_i18n_tr("Invalid font"), "无效的字体");
    YAMD_CHECK_STR(yamd_i18n_tr("Not a translated key"), "Not a translated key");
    YAMD_CHECK_STR(yamd_i18n_tr(""), "");
    YAMD_CHECK_STR(yamd_i18n_tr(NULL), "");
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);

    /* Locale mapping with only the built-ins installed: tags are
     * case-insensitive, encodings and modifiers are ignored, regions fall
     * back to the base language, and Chinese defaults to Simplified when no
     * Traditional pack is installed. */
    YAMD_CHECK_STR(yamd_i18n_match_locale("zh_CN.UTF-8"), "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_match_locale("zh-Hans-CN"), "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_match_locale("zh_SG"), "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_match_locale("zh_TW@euro"), "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_match_locale("en_US.UTF-8"), "en");
    YAMD_CHECK_STR(yamd_i18n_match_locale("EN-gb"), "en");
    YAMD_CHECK(yamd_i18n_match_locale("fr_FR.UTF-8") == NULL);
    YAMD_CHECK(yamd_i18n_match_locale("pt-BR") == NULL);
    YAMD_CHECK(yamd_i18n_match_locale("C") == NULL);
    YAMD_CHECK(yamd_i18n_match_locale("POSIX") == NULL);
    YAMD_CHECK(yamd_i18n_match_locale("") == NULL);
    YAMD_CHECK(yamd_i18n_match_locale(NULL) == NULL);
    YAMD_CHECK(yamd_i18n_match_locale("zh CN") == NULL);

    /* System language: the YAMD_LANG override wins, unknown or unmapped
     * values fall back to English; without an override the OS locale is used
     * and always resolves to an installed language. */
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "zh_CN.UTF-8"), 1);
    YAMD_CHECK_STR(yamd_i18n_system_language(), "zh-CN");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "en_US"), 1);
    YAMD_CHECK_STR(yamd_i18n_system_language(), "en");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "fr_FR"), 1);
    YAMD_CHECK_STR(yamd_i18n_system_language(), "en");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", NULL), 1);
    sys = yamd_i18n_system_language();
    YAMD_CHECK(sys != NULL && sys[0] != '\0');
    YAMD_CHECK_INT(yamd_i18n_has_language(sys), 1);
#if defined(_WIN32)
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE)
        YAMD_CHECK(strncmp(sys, "zh-", 3) == 0);
#endif
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "en"), 1);

    snprintf(path, sizeof path, "%s/10-de.json", lang);
    YAMD_CHECK_INT(settings_write_text(
                       path,
                       "{\"id\":\"de\",\"name\":\"Deutsch\",\"version\":2,\"strings\":{"
                       "\"File\":\"Datei\",\"Preferences\":\"Einstellungen\","
                       "\"Only Pack\":\"Nur Paket\",\"\\u4e2d\\u6587\":\"中文\"}}\n"),
                   1);
    snprintf(path, sizeof path, "%s/20-bom.json", lang);
    YAMD_CHECK_INT(settings_write_text(
                       path,
                       "\xEF\xBB\xBF{\"id\":\"bom\",\"name\":\"BOM Lang\","
                       "\"strings\":{\"Save\":\"Save-BOM\"}}\n"),
                   1);
    snprintf(path, sizeof path, "%s/30-bad.json", lang);
    YAMD_CHECK_INT(settings_write_text(path, "{\"id\":\"bad\",\"name\":\"Bad\",\"strings\":{"), 1);
    snprintf(path, sizeof path, "%s/40-dup-en.json", lang);
    YAMD_CHECK_INT(settings_write_text(
                       path, "{\"id\":\"en\",\"name\":\"Fake\",\"strings\":{\"File\":\"X\"}}"), 1);
    snprintf(path, sizeof path, "%s/50-dup-de.json", lang);
    YAMD_CHECK_INT(settings_write_text(
                       path, "{\"id\":\"de\",\"name\":\"Again\",\"strings\":{\"File\":\"Y\"}}"), 1);
    snprintf(path, sizeof path, "%s/60-badid.json", lang);
    YAMD_CHECK_INT(settings_write_text(
                       path, "{\"id\":\"bad id\",\"name\":\"Bad Id\",\"strings\":{\"File\":\"Z\"}}"),
                   1);
    snprintf(path, sizeof path, "%s/70-noname.json", lang);
    YAMD_CHECK_INT(settings_write_text(path, "{\"id\":\"noname\",\"strings\":{}}"), 1);

    YAMD_CHECK_INT(yamd_i18n_load_packs(cfg), 2);
    YAMD_CHECK_INT(yamd_i18n_language_count(), 4);
    YAMD_CHECK_STR(yamd_i18n_language_id(2), "de");
    YAMD_CHECK_STR(yamd_i18n_language_name(2), "Deutsch");
    YAMD_CHECK_STR(yamd_i18n_language_id(3), "bom");
    YAMD_CHECK_STR(yamd_i18n_language_name(3), "BOM Lang");
    YAMD_CHECK_INT(yamd_i18n_find_language("de"), 2);
    YAMD_CHECK_INT(yamd_i18n_find_language("bom"), 3);

    YAMD_CHECK_INT(yamd_i18n_set_language("de"), 1);
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "Datei");
    YAMD_CHECK_STR(yamd_i18n_tr("Only Pack"), "Nur Paket");
    YAMD_CHECK_STR(yamd_i18n_tr("中文"), "中文");
    YAMD_CHECK_STR(yamd_i18n_tr("Edit"), "Edit");
    YAMD_CHECK_INT(yamd_i18n_set_language("bom"), 1);
    YAMD_CHECK_STR(yamd_i18n_tr("Save"), "Save-BOM");
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "File");

    /* Installed packs join the locale mapping: exact and base matches, pack
     * ids beat the English fallback, and YAMD_LANG selects a pack. */
    YAMD_CHECK_STR(yamd_i18n_match_locale("de_DE.UTF-8"), "de");
    YAMD_CHECK_STR(yamd_i18n_match_locale("DE-at"), "de");
    YAMD_CHECK_STR(yamd_i18n_match_locale("bom"), "bom");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "de_DE.UTF-8"), 1);
    YAMD_CHECK_STR(yamd_i18n_system_language(), "de");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "DE"), 1);
    YAMD_CHECK_STR(yamd_i18n_system_language(), "de");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "pt-BR"), 1);
    YAMD_CHECK_STR(yamd_i18n_system_language(), "en");

    /* Traditional Chinese and another regional pack: zh_TW/zh_HK/zh_Hant
     * pick the Traditional pack once installed; a regional locale falls back
     * to an installed language sharing its base (fr_FR -> fr-CA). */
    snprintf(path, sizeof path, "%s/80-zh-tw.json", lang);
    YAMD_CHECK_INT(settings_write_text(
                       path, "{\"id\":\"zh-TW\",\"name\":\"繁體中文\","
                             "\"strings\":{\"File\":\"檔案\"}}"),
                   1);
    snprintf(path, sizeof path, "%s/90-fr-ca.json", lang);
    YAMD_CHECK_INT(settings_write_text(
                       path, "{\"id\":\"fr-CA\",\"name\":\"Français (Canada)\","
                             "\"strings\":{\"File\":\"Fichier\"}}"),
                   1);
    YAMD_CHECK_INT(yamd_i18n_load_packs(cfg), 2);
    YAMD_CHECK_INT(yamd_i18n_language_count(), 6);
    YAMD_CHECK_STR(yamd_i18n_language_id(4), "zh-TW");
    YAMD_CHECK_STR(yamd_i18n_language_id(5), "fr-CA");
    YAMD_CHECK_STR(yamd_i18n_match_locale("zh_TW.UTF-8"), "zh-TW");
    YAMD_CHECK_STR(yamd_i18n_match_locale("zh_HK"), "zh-TW");
    YAMD_CHECK_STR(yamd_i18n_match_locale("zh-Hant"), "zh-TW");
    YAMD_CHECK_STR(yamd_i18n_match_locale("zh_CN"), "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_match_locale("fr_FR.UTF-8"), "fr-CA");
    YAMD_CHECK_STR(yamd_i18n_match_locale("fr"), "fr-CA");
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-TW"), 1);
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "檔案");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "zh_HK.UTF-8"), 1);
    YAMD_CHECK_STR(yamd_i18n_system_language(), "zh-TW");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "en"), 1);

    yamd_i18n_shutdown();
    YAMD_CHECK_INT(yamd_i18n_language_count(), 2);
    YAMD_CHECK_STR(yamd_i18n_language(), "en");
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "File");

    /* Default ui_language follows the system language; config.jsonc wins
     * when it carries a valid id, while a missing or invalid value keeps the
     * system default. */
    yamd_settings_defaults(&s);
    YAMD_CHECK_STR(s.ui_language, "en");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "zh_CN.UTF-8"), 1);
    yamd_settings_defaults(&s);
    YAMD_CHECK_STR(s.ui_language, "zh-CN");
    YAMD_CHECK_INT(settings_write_text(cfg, "{ \"dark_mode\": true }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.ui_language, "zh-CN");
    YAMD_CHECK_INT(settings_write_text(cfg, "{ \"ui_language\": \"en\" }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.ui_language, "en");
    YAMD_CHECK_INT(settings_write_text(cfg, "{ \"ui_language\": \"bad lang!\" }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.ui_language, "zh-CN");
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "en"), 1);
    yamd_settings_defaults(&s);
    YAMD_CHECK_STR(s.ui_language, "en");
    YAMD_CHECK_INT(yamd_settings_clean_ui_language(" zh-CN ", clean, sizeof clean), 1);
    YAMD_CHECK_STR(clean, "zh-CN");
    YAMD_CHECK_INT(yamd_settings_clean_ui_language("de_DE.1-x", clean, sizeof clean), 1);
    YAMD_CHECK_STR(clean, "de_DE.1-x");
    YAMD_CHECK_INT(yamd_settings_clean_ui_language("", clean, sizeof clean), 0);
    YAMD_CHECK_INT(yamd_settings_clean_ui_language("   ", clean, sizeof clean), 0);
    YAMD_CHECK_INT(yamd_settings_clean_ui_language("zh CN", clean, sizeof clean), 0);
    YAMD_CHECK_INT(yamd_settings_clean_ui_language("zh/CN", clean, sizeof clean), 0);
    YAMD_CHECK_INT(yamd_settings_clean_ui_language(NULL, clean, sizeof clean), 0);
    memset(raw, 'a', sizeof raw - 1);
    raw[sizeof raw - 1] = '\0';
    YAMD_CHECK_INT(yamd_settings_clean_ui_language(raw, clean, sizeof clean), 0);

    YAMD_CHECK_INT(settings_write_text(cfg, "{ \"ui_language\": \" zh-CN \" }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_STR(s.ui_language, "zh-CN");
    YAMD_CHECK_INT(yamd_settings_save(&s, cfg2), 1);
    yamd_settings_defaults(&s);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg2), 1);
    YAMD_CHECK_STR(s.ui_language, "zh-CN");
    YAMD_CHECK_INT(settings_write_text(cfg2, "{ \"ui_language\": \"bad lang!\" }\n"), 1);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg2), 1);
    YAMD_CHECK_STR(s.ui_language, "en");
    yamd_i18n_init();
    settings_restore_env("YAMD_LANG", old_lang_p ? old_lang : NULL);
    yamd_test_temp_cleanup(dir);
}

static cui_rect pref_rect_titled(yamd_ui *ui, const char *title, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, title) ^ 0xD1A106u));
    cui_push_id(ctx, "preferences");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

/* TC-PREF-005: Preferences General page language selection (FR-PREF-003):
 * built-in Chinese and pack languages are listed, Save switches the live
 * interface immediately and writes ui_language to config.jsonc, the choice
 * persists across restart, an unknown id is rejected in Preferences, an
 * uninstalled saved id falls back to the system language (English when
 * nothing matches), and without a saved ui_language the app starts in the
 * system language including an installed pack it selects. */
static void case_pref_language_ui(void) {
    /* FR-PREF-003 */
    char dir[1024], lang[1100], cfg[1100], cfg2[1100], path[1300], old_lang[128];
    const char *old_lang_p = getenv("YAMD_LANG");
    yamd_app app, app2, app3;
    yamd_ui *ui;
    yamd_settings loaded;
    int ok = 1;

    if (old_lang_p) do { char *dst_p = old_lang; size_t mn = strlen(old_lang_p); if (mn >= sizeof old_lang) mn = sizeof old_lang - 1; memcpy(dst_p, old_lang_p, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(lang, sizeof lang, "%s/lang", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(cfg2, sizeof cfg2, "%s/unknown.jsonc", dir);
    if (!settings_mkdir(lang)) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    snprintf(path, sizeof path, "%s/de.json", lang);
    if (!settings_write_text(
            path,
            "{\"id\":\"de\",\"name\":\"Deutsch\",\"strings\":{"
            "\"File\":\"Datei\",\"Preferences\":\"Einstellungen\","
            "\"Preferences saved\":\"Einstellungen gespeichert\","
            "\"Restore previous session\":\"Vorherige Sitzung wiederherstellen\"}}\n")) {
        yamd_test_temp_cleanup(dir);
        return;
    }

    ui = yamd_ui_create(900, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    yamd_settings_defaults(&app.settings);
    YAMD_CHECK_INT(yamd_settings_save(&app.settings, cfg), 1);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_STR(yamd_i18n_language(), "en");
    YAMD_CHECK_STR(app.settings.ui_language, "en");
    YAMD_CHECK_STR(app.title, "Untitled - YaMD");

    /* English UI: General lists en, zh-CN and the German pack; select the
     * pack and Save. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.preferences_language, "en");
    YAMD_CHECK(pref_rect(ui, "language").w > 0.0f);
    YAMD_CHECK(pref_rect_xor(ui, "Restore previous session", 0x5D17C002u).w > 0.0f);
    pref_click(&app, ui, "language");
    pref_key(&app, ui, CUI_KEY_DOWN);
    pref_key(&app, ui, CUI_KEY_DOWN);
    pref_key(&app, ui, CUI_KEY_ENTER);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.preferences_language, "de");
    pref_click(&app, ui, "Save");
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.settings.ui_language, "de");
    YAMD_CHECK_STR(yamd_i18n_language(), "de");
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "Datei");
    YAMD_CHECK_STR(yamd_i18n_tr("Edit"), "Edit");
    YAMD_CHECK_STR(app.message, "Einstellungen gespeichert");
    YAMD_CHECK_STR(app.title, "Untitled - YaMD");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.ui_language, "de");
    yamd_app_free(&app);

    /* Restart with the same config: the pack language is active again. */
    yamd_app_init(&app2);
    do { char *dst_p = app2.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app2.settings_path) mn = sizeof app2.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app2, NULL), 1);
    YAMD_CHECK_STR(yamd_i18n_language(), "de");
    YAMD_CHECK_STR(app2.settings.ui_language, "de");
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "Datei");
    YAMD_CHECK_STR(app2.title, "Untitled - YaMD");
    YAMD_CHECK_INT(yamd_app_command(&app2, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app2, ui, 2);
    YAMD_CHECK_STR(app2.shell.preferences_language, "de");

    /* Switch to the built-in Chinese through the apply path: all UI text
     * switches in the same save, including the saved message and title. */
    do { char *dst_p = app2.shell.preferences_language; size_t mn = strlen("zh-CN"); if (mn >= sizeof app2.shell.preferences_language) mn = sizeof app2.shell.preferences_language - 1; memcpy(dst_p, "zh-CN", mn); dst_p[mn] = '\0'; } while (0);
    app2.shell.preferences_open = false;
    app2.shell.preferences_save_page = YAMD_PREF_PAGE_GENERAL;
    app2.shell.preferences_save_pending = 1;
    pref_frame_n(&app2, ui, 2);
    YAMD_CHECK_STR(app2.settings.ui_language, "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_language(), "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "文件");
    YAMD_CHECK_STR(app2.message, "偏好设置已保存");
    YAMD_CHECK_STR(app2.title, "未命名 - YaMD");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.ui_language, "zh-CN");

    /* The rendered dialog is Chinese too: its title is the localized id
     * scope and the Save button is found under its translated label. */
    YAMD_CHECK_INT(yamd_app_command(&app2, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app2, ui, 2);
    YAMD_CHECK_STR(app2.shell.preferences_language, "zh-CN");
    YAMD_CHECK(pref_rect_titled(ui, "偏好设置", "保存").w > 0.0f);
    YAMD_CHECK(pref_rect_titled(ui, "偏好设置", "language").w > 0.0f);
    app2.shell.preferences_open = false;

    /* Unknown id rejected: language and saved settings stay unchanged. */
    do { char *dst_p = app2.shell.preferences_language; size_t mn = strlen("xx-unknown"); if (mn >= sizeof app2.shell.preferences_language) mn = sizeof app2.shell.preferences_language - 1; memcpy(dst_p, "xx-unknown", mn); dst_p[mn] = '\0'; } while (0);
    app2.shell.preferences_save_page = YAMD_PREF_PAGE_GENERAL;
    app2.shell.preferences_save_pending = 1;
    pref_frame_n(&app2, ui, 2);
    YAMD_CHECK_STR(app2.message, "未知的界面语言");
    YAMD_CHECK_STR(app2.settings.ui_language, "zh-CN");
    YAMD_CHECK_STR(yamd_i18n_language(), "zh-CN");

    /* Back to English. */
    do { char *dst_p = app2.shell.preferences_language; size_t mn = strlen("en"); if (mn >= sizeof app2.shell.preferences_language) mn = sizeof app2.shell.preferences_language - 1; memcpy(dst_p, "en", mn); dst_p[mn] = '\0'; } while (0);
    app2.shell.preferences_save_page = YAMD_PREF_PAGE_GENERAL;
    app2.shell.preferences_save_pending = 1;
    pref_frame_n(&app2, ui, 2);
    YAMD_CHECK_STR(app2.settings.ui_language, "en");
    YAMD_CHECK_STR(yamd_i18n_language(), "en");
    YAMD_CHECK_STR(app2.message, "Preferences saved");
    YAMD_CHECK_STR(app2.title, "Untitled - YaMD");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.ui_language, "en");
    ok = 1;
    yamd_app_free(&app2);

    /* A saved language whose pack is not installed falls back to English. */
    if (settings_write_text(cfg2, "{ \"ui_language\": \"xx-unknown\" }\n"))
        ok = 1;
    else
        ok = 0;
    YAMD_CHECK(ok);
    yamd_app_init(&app3);
    do { char *dst_p = app3.settings_path; size_t mn = strlen(cfg2); if (mn >= sizeof app3.settings_path) mn = sizeof app3.settings_path - 1; memcpy(dst_p, cfg2, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app3, NULL), 1);
    YAMD_CHECK_STR(yamd_i18n_language(), "en");
    YAMD_CHECK_STR(app3.settings.ui_language, "en");
    YAMD_CHECK_STR(app3.title, "Untitled - YaMD");
    yamd_app_free(&app3);

    /* System language is the default when config.jsonc does not choose one:
     * YAMD_LANG stands in for the OS UI locale. No file is needed; the app
     * starts Chinese and the General page shows the system language. */
    snprintf(cfg2, sizeof cfg2, "%s/system.jsonc", dir);
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "zh_CN.UTF-8"), 1);
    yamd_app_init(&app3);
    do { char *dst_p = app3.settings_path; size_t mn = strlen(cfg2); if (mn >= sizeof app3.settings_path) mn = sizeof app3.settings_path - 1; memcpy(dst_p, cfg2, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app3, NULL), 1);
    YAMD_CHECK_STR(yamd_i18n_language(), "zh-CN");
    YAMD_CHECK_STR(app3.settings.ui_language, "zh-CN");
    YAMD_CHECK_STR(app3.title, "未命名 - YaMD");
    YAMD_CHECK_INT(yamd_app_command(&app3, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app3, ui, 2);
    YAMD_CHECK_STR(app3.shell.preferences_language, "zh-CN");
    YAMD_CHECK(pref_rect_titled(ui, "偏好设置", "language").w > 0.0f);
    app3.shell.preferences_open = false;
    yamd_app_free(&app3);

    /* A saved ui_language overrides the system language. */
    YAMD_CHECK_INT(settings_write_text(cfg2, "{ \"ui_language\": \"en\" }\n"), 1);
    yamd_app_init(&app3);
    do { char *dst_p = app3.settings_path; size_t mn = strlen(cfg2); if (mn >= sizeof app3.settings_path) mn = sizeof app3.settings_path - 1; memcpy(dst_p, cfg2, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app3, NULL), 1);
    YAMD_CHECK_STR(yamd_i18n_language(), "en");
    YAMD_CHECK_STR(app3.settings.ui_language, "en");
    YAMD_CHECK_STR(app3.title, "Untitled - YaMD");
    yamd_app_free(&app3);

    /* An unknown saved id falls back to the system language. */
    YAMD_CHECK_INT(settings_write_text(cfg2, "{ \"ui_language\": \"xx-unknown\" }\n"), 1);
    yamd_app_init(&app3);
    do { char *dst_p = app3.settings_path; size_t mn = strlen(cfg2); if (mn >= sizeof app3.settings_path) mn = sizeof app3.settings_path - 1; memcpy(dst_p, cfg2, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app3, NULL), 1);
    YAMD_CHECK_STR(yamd_i18n_language(), "zh-CN");
    YAMD_CHECK_STR(app3.settings.ui_language, "zh-CN");
    YAMD_CHECK_STR(app3.title, "未命名 - YaMD");
    yamd_app_free(&app3);

    /* The system locale can select an installed pack: a German UI picks the
     * de pack from <config dir>/lang through a missing config's defaults. */
    YAMD_CHECK_INT(settings_test_setenv("YAMD_LANG", "de_DE.UTF-8"), 1);
    snprintf(cfg2, sizeof cfg2, "%s/packed.jsonc", dir);
    yamd_app_init(&app3);
    do { char *dst_p = app3.settings_path; size_t mn = strlen(cfg2); if (mn >= sizeof app3.settings_path) mn = sizeof app3.settings_path - 1; memcpy(dst_p, cfg2, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app3, NULL), 1);
    YAMD_CHECK_STR(yamd_i18n_language(), "de");
    YAMD_CHECK_STR(app3.settings.ui_language, "de");
    YAMD_CHECK_STR(yamd_i18n_tr("File"), "Datei");
    YAMD_CHECK_INT(yamd_app_command(&app3, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app3, ui, 2);
    YAMD_CHECK_STR(app3.shell.preferences_language, "de");
    YAMD_CHECK(pref_rect_titled(ui, "Einstellungen", "language").w > 0.0f);
    app3.shell.preferences_open = false;
    yamd_app_free(&app3);

    yamd_ui_destroy(ui);
    yamd_i18n_init();
    settings_restore_env("YAMD_LANG", old_lang_p ? old_lang : NULL);
    yamd_test_temp_cleanup(dir);
}

/* A control inside the Open picker, looked up under its localized id
 * scopes: the picker id, then CUI's modal id derived from the dialog title. */
static cui_rect i18n_picker_rect(yamd_ui *ui, const char *title, const char *id_str,
                                 unsigned xor_mask) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id(ctx, "open-file-picker");
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, title) ^ 0xD1A106u));
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str) ^ (cui_id)xor_mask);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

/* TC-I18N-002: CUI built-in text and service error messages follow the
 * interface language. The translator is installed on the UI context so CUI's
 * own labels (file picker buttons, column titles, placeholders, tooltips)
 * translate through the same table; switching the language changes them on
 * the next frame without recreating the UI. Service errors are formatted
 * through the active language too, while the internal "cancelled" sentinel
 * stays in English for the shell's strcmp. */
static void case_i18n_ui_and_errors(void) {
    char dir[1024], a[1100], missing[1100], err[256];
    yamd_ui *ui;
    cui_ctx *ctx;
    yamd_app app;
    cui_rect r;
    yamd_doc doc;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(missing, sizeof missing, "%s/missing.md", dir);
    YAMD_CHECK_INT(settings_write_text(a, "# A\n"), 1);

    yamd_i18n_init();
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);

    /* CUI's built-in strings go through the translator installed by
     * yamd_ui_create; a missing key falls back to its English source. */
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    YAMD_CHECK_STR(cui_translate(ctx, "Cancel"), "取消");
    YAMD_CHECK_STR(cui_translate(ctx, "Open"), "打开");
    YAMD_CHECK_STR(cui_translate(ctx, "File name"), "文件名");
    YAMD_CHECK_STR(cui_translate(ctx, "Date modified"), "修改日期");
    YAMD_CHECK_STR(cui_translate(ctx, "All files"), "所有文件");
    YAMD_CHECK_STR(cui_translate(ctx, "No such built-in label"), "No such built-in label");
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    YAMD_CHECK_STR(cui_translate(ctx, "Cancel"), "Cancel");
    YAMD_CHECK_STR(cui_translate(ctx, "File name"), "File name");
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    YAMD_CHECK_STR(cui_translate(ctx, "Cancel"), "取消");

    /* The real file picker renders those translated strings: the Open
     * dialog shows 取消/打开, 所有文件, 文件名 and the localized column
     * titles rather than CUI's English defaults. */
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    do { char *dst_p = app.settings.ui_language; size_t mn = strlen("zh-CN"); if (mn >= sizeof app.settings.ui_language) mn = sizeof app.settings.ui_language - 1; memcpy(dst_p, "zh-CN", mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    YAMD_CHECK_STR(yamd_i18n_language(), "zh-CN");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_OPEN), 1);
    pref_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.open_picker_open);
    r = i18n_picker_rect(ui, "打开", "取消", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    r = i18n_picker_rect(ui, "打开", "打开", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    r = i18n_picker_rect(ui, "打开", "所有文件", 0xC0EC0001u);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    r = i18n_picker_rect(ui, "打开", "Cancel", 0);
    YAMD_CHECK(r.w <= 0.0f || r.h <= 0.0f);
    r = i18n_picker_rect(ui, "打开", "All files", 0xC0EC0001u);
    YAMD_CHECK(r.w <= 0.0f || r.h <= 0.0f);
    yamd_app_free(&app);

    /* Service error messages are formatted in the active language. */
    yamd_doc_init(&doc);
    err[0] = '\0';
    YAMD_CHECK_FALSE(yamd_file_open(&doc, missing, err, sizeof err));
    YAMD_CHECK(strstr(err, "无法读取") != NULL);
    YAMD_CHECK(strstr(err, "cannot read") == NULL);
    yamd_doc_free(&doc);
    err[0] = '\0';
    YAMD_CHECK_FALSE(yamd_fileop_new_file(dir, "", NULL, 0, err, sizeof err));
    YAMD_CHECK_STR(err, "必须填写名称");
    err[0] = '\0';
    YAMD_CHECK_FALSE(yamd_import_file(missing, NULL, NULL, err, sizeof err));
    YAMD_CHECK(strstr(err, "不支持的导入格式") != NULL);
    err[0] = '\0';
    YAMD_CHECK_FALSE(yamd_import_file(a, NULL, NULL, err, sizeof err));
    YAMD_CHECK(strstr(err, "不支持的导入格式") != NULL);
    YAMD_CHECK_STR(YAMD_TE("cancelled"), "cancelled");
    YAMD_CHECK_STR(YAMD_TE("no path given"), "未提供路径");

    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    YAMD_CHECK_STR(YAMD_TE("no path given"), "no path given");
    YAMD_CHECK_STR(cui_translate(ctx, "Cancel"), "Cancel");

    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-I18N-003: every command that appears in a menu has a Chinese label
 * (export-format proper names such as HTML/PDF keep their own spelling), the
 * menu-bar titles and every hand-written menu row (spelling "Learn word")
 * are translated too. Guards against adding a command row without a zh-CN
 * entry: the sorted table would silently fall back to English. */
static void case_i18n_menu_labels(void) {
    static const struct {
        const char *src;
        const char *zh;
    } k_menu_rows[] = {
        { "File", "文件" }, { "Edit", "编辑" }, { "View", "视图" },
        { "Format", "格式" }, { "Export", "导出" }, { "Help", "帮助" },
        { "Revert to saved", "恢复到已保存版本" },
        { "Paste as plain text", "粘贴为纯文本" },
        { "Copy Markdown source", "复制 Markdown 源码" },
        { "Copy as HTML code", "复制为 HTML 代码" },
        { "Copy without theme styles", "复制时不带主题样式" },
        { "Copy plain text only", "仅复制纯文本" },
        { "Fullscreen", "全屏" },
        { "Always on top", "窗口置顶" },
        { "Document remote images", "本文档远程图片" },
        { "Auto indent code", "代码自动缩进" },
        { "Learn word", "学习单词" }
    };
    size_t i;
    int menu_cmds = 0;

    yamd_i18n_init();
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    for (i = 0; i < sizeof k_menu_rows / sizeof k_menu_rows[0]; i++)
        YAMD_CHECK_STR(yamd_i18n_tr(k_menu_rows[i].src), k_menu_rows[i].zh);
    for (i = 0; i < yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *e = &yamd_cmd_table[i];
        const char *tr;
        if (!(e->place & YAMD_CMD_IN_MENU)) continue;
        if (yamd_cmd_export_format(e->id) >= 0) continue;
        tr = yamd_i18n_tr(e->label);
        YAMD_CHECK(tr != e->label && strcmp(tr, e->label) != 0);
        menu_cmds++;
    }
    YAMD_CHECK(menu_cmds > 0);
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    YAMD_CHECK_STR(yamd_i18n_tr("Fullscreen"), "Fullscreen");
}

/* View > Dark mode switches the CUI chrome theme (menus, tabs, sidebar, dialogs,
 * status bar background tokens) together with the canvas, and back again. */
static void case_dark_chrome_sync(void) {
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(1000, 700, 1.0f);
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_color bg;
    int f;

    YAMD_CHECK(ui != NULL && ctx != NULL);
    if (!ui || !ctx) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0'; /* do not write the user's config during the test */

    for (f = 0; f < 20; f++) {
        yamd_ui_begin(ui, 0.05f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    bg = cui_color_of(ctx, CUI_COLOR_BACKGROUND);
    YAMD_CHECK_INT((int)cui_get_theme_mode(ctx), (int)CUI_THEME_LIGHT);
    YAMD_CHECK(app.shell.dark == 0 && bg.r > 200);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TOGGLE_DARK), 1);
    YAMD_CHECK_INT(app.shell.dark, 1);
    for (f = 0; f < 40; f++) {
        yamd_ui_begin(ui, 0.05f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    bg = cui_color_of(ctx, CUI_COLOR_BACKGROUND);
    YAMD_CHECK_INT((int)cui_get_theme_mode(ctx), (int)CUI_THEME_DARK);
    YAMD_CHECK(bg.r < 80 && bg.g < 80 && bg.b < 80);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TOGGLE_DARK), 1);
    YAMD_CHECK_INT(app.shell.dark, 0);
    for (f = 0; f < 40; f++) {
        yamd_ui_begin(ui, 0.05f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    bg = cui_color_of(ctx, CUI_COLOR_BACKGROUND);
    YAMD_CHECK_INT((int)cui_get_theme_mode(ctx), (int)CUI_THEME_LIGHT);
    YAMD_CHECK(bg.r > 200);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_pref_builtin_theme_selectors(void) {
    /* FR-UI-002 */
    char dir[1024], cfg[1100];
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(900, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    yamd_settings_defaults(&app.settings);
    YAMD_CHECK_INT(yamd_settings_save(&app.settings, cfg), 1);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    pref_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    pref_frame_n(&app, ui, 2);
    pref_page(&app, ui, YAMD_PREF_PAGE_APPEARANCE);
    pref_frame_n(&app, ui, 2);
    {
        char prev_lang[32];
        snprintf(prev_lang, sizeof prev_lang, "%s", yamd_i18n_language());
        YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
        pref_frame_n(&app, ui, 3);
        YAMD_CHECK_STR(YAMD_T("Custom CSS file name..."), "自定义 CSS 文件名...");
        YAMD_CHECK_STR(YAMD_T("Light theme"), "浅色主题");
        YAMD_CHECK_STR(YAMD_T("Quote"), "引用");
        YAMD_CHECK_STR(YAMD_T("Math block"), "数学块");
        YAMD_CHECK_INT(yamd_i18n_set_language(prev_lang), 1);
        pref_frame_n(&app, ui, 2);
    }
    {
        cui_rect br = pref_rect(ui, "preferences-body");
        cui_rect rl = pref_rect(ui, "light-theme");
        cui_rect rd = pref_rect(ui, "dark-theme");
        cui_rect ff = pref_rect(ui, "font-family");
        cui_rect fs = pref_rect(ui, "font-size");
        cui_rect sb = pref_rect_xor(ui, "Show status bar", 0x5D17C002u);
        YAMD_CHECK(rl.w > 0.0f && rd.w > 0.0f);
        YAMD_CHECK(rl.y >= br.y - 0.5f && rl.y + rl.h <= br.y + br.h + 0.5f);
        YAMD_CHECK(rd.y >= br.y - 0.5f && rd.y + rd.h <= br.y + br.h + 0.5f);
        YAMD_CHECK(sb.y >= br.y - 0.5f && sb.y + sb.h <= br.y + br.h + 0.5f);
        /* Built-in presets need no second input or duplicate dropdown beside them. */
        YAMD_CHECK(pref_rect(ui, "builtin-light-theme").w == 0.0f);
        YAMD_CHECK(pref_rect(ui, "builtin-dark-theme").w == 0.0f);
        YAMD_CHECK(pref_rect(ui, "light-theme-custom").w == 0.0f);
        YAMD_CHECK(pref_rect(ui, "dark-theme-custom").w == 0.0f);
        YAMD_CHECK(!app.shell.preferences_theme_custom_ui[0]);
        YAMD_CHECK(!app.shell.preferences_theme_custom_ui[1]);
        /* Font family and font size share one row: aligned tops and equal heights. */
        YAMD_CHECK(fs.y >= br.y - 0.5f && fs.y + fs.h <= br.y + br.h + 0.5f);
        YAMD_CHECK(fabsf(ff.y - fs.y) <= 0.5f);
        YAMD_CHECK(fabsf(ff.h - fs.h) <= 0.5f);
        YAMD_CHECK(fs.x >= ff.x + ff.w - 1.0f);

        /* Preset selection updates the theme name without showing an input. */
        pref_click(&app, ui, "light-theme");
        pref_key(&app, ui, CUI_KEY_DOWN);
        pref_key(&app, ui, CUI_KEY_ENTER);
        pref_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.shell.preferences_light_theme, "newsprint");
        YAMD_CHECK(!app.shell.preferences_theme_custom_ui[0]);

        /* Custom item expands a single input directly below the dropdown. */
        pref_click(&app, ui, "light-theme");
        {
            int k;
            for (k = 0; k < 5; k++) pref_key(&app, ui, CUI_KEY_DOWN);
        }
        pref_key(&app, ui, CUI_KEY_ENTER);
        pref_frame_n(&app, ui, 2);
        YAMD_CHECK(app.shell.preferences_theme_custom_ui[0]);
        {
            cui_rect ci = pref_rect(ui, "light-theme-custom");
            YAMD_CHECK(ci.w > 0.0f);
            YAMD_CHECK(ci.y >= pref_rect(ui, "light-theme").y + pref_rect(ui, "light-theme").h - 0.5f);
        }
        pref_replace(&app, ui, "light-theme-custom", "my-paper");
        pref_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.shell.preferences_light_theme, "my-paper");

        /* Picking a preset again collapses the custom input (UP from custom idx 6 to idx 1). */
        pref_click(&app, ui, "light-theme");
        {
            int k;
            for (k = 0; k < 5; k++) pref_key(&app, ui, CUI_KEY_UP);
        }
        pref_key(&app, ui, CUI_KEY_ENTER);
        pref_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.shell.preferences_light_theme, "newsprint");
        YAMD_CHECK(!app.shell.preferences_theme_custom_ui[0]);

        /* Dark theme dropdown selection (night idx 2 -> whitey idx 4). */
        pref_click(&app, ui, "dark-theme");
        pref_key(&app, ui, CUI_KEY_DOWN);
        pref_key(&app, ui, CUI_KEY_DOWN);
        pref_key(&app, ui, CUI_KEY_ENTER);
        pref_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.shell.preferences_dark_theme, "whitey");

        pref_set_number(&app, ui, "font-size", "20");
        YAMD_CHECK(app.shell.preferences_font_size == 20.0);

        {
            int prev_sb = app.shell.preferences_show_status_bar;
            pref_click_xor(&app, ui, "Show status bar", 0x5D17C002u);
            YAMD_CHECK_INT(app.shell.preferences_show_status_bar, !prev_sb);
        }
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
      case_pref_dialog_pages },
    { "TC-PREF-003b", "深色界面主题：视图深色模式同步切换 CUI 外壳与菜单/对话框主题 token，切回浅色恢复", 4,
      case_dark_chrome_sync },
    { "TC-PREF-THEME-UI", "外观页主题选择：每种模式单一主题下拉框（内置预设直接选、自定义文件名按需展开输入，无重复控件），中文词条完整翻译，字体与字号同行同高且首屏无挤压", 4,
      case_pref_builtin_theme_selectors },
    { "TC-PREF-004", "偏好设置滚动与适配：左右栏结构（左侧导航列、右侧正文）、对话框不超出窗口且页脚留在面板内、所有页共享固定正文高度（切页不改变对话框大小不跳动）、Image/Export 长页在受限高度下出现常显滚动条、滚轮可达底部字段与末行菜单按钮并生效、切页回到顶部、短页无滚动条", 4,
      case_pref_scroll_body },
    { "TC-PREF-005", "界面语言：偏好 General 页列出内置中文与语言包、保存立即切换界面文字并写入 ui_language、重启恢复、未知语言拒绝、未安装语言包与未配置时按系统语言回退/自动选择（含语言包）", 4,
      case_pref_language_ui },
    { "TC-I18N-001", "国际化与语言包：内置中英文切换与回退、区域标识映射与系统语言检测、语言包扫描（BOM/转义/未知字段/坏文件/重复 id 跳过）、ui_language 配置校验读写", 3,
      case_i18n_language_packs },
    { "TC-I18N-002", "i18n 覆盖 CUI 内建文案与服务错误：文件选择器按钮/占位符/列标题随语言切换、切换即时生效、服务层 err 按当前语言格式化且 cancelled 哨兵保持英文", 3,
      case_i18n_ui_and_errors },
    { "TC-I18N-003", "菜单项中文翻译完整：全部菜单命令标签、菜单栏标题与右键菜单“学习单词”均有中文译文，导出格式专名保持原样", 3,
      case_i18n_menu_labels },
    { "TC-CMD-003", "自定义快捷键：keybindings.jsonc 与偏好 Shortcuts 页改绑、旧键失效、Save 持久化并立即生效、Close/Esc 丢弃、清除绑定、坏文件回退默认", 4,
      case_keymap_rebind_ui },
    { "TC-CMD-004", "快捷键冲突检测：重复组合报告冲突并在偏好页标出、解析忽略非法项、保存回读与特殊字符转义", 4,
      case_keymap_conflicts },
    { "TC-CMD-005", "默认快捷键：全部内置键位映射到对应命令并经真实窗口加速键路径逐个触发", 4,
      case_keymap_defaults },
    { "TC-CMD-005-TYPORA", "Typora 默认键位全表核对（03 §3.8.1）：命令映射或原生路径逐项命中、默认键位零冲突、复制/粘贴纯文本别名可用（FR-CMD-001）", 4,
      case_keymap_typora_coverage },
    { "TC-FIND-011", "自动配对：括号/引号与 Markdown 符号开关、闭合符跳过、选区包裹含 = $ ^、单步撤销与 Editor 偏好持久化即时生效", 4,
      case_auto_pair },
    { "TC-WYS-036", "智能标点：智能引号/破折号/省略号输入转换、选区包裹、成对引号与闭合跳过、转义、代码区忽略、偏好开关持久化与即时生效", 4,
      case_smart_punct }
};


const yamd_test_suite yamd_suite_settings = { "settings", k_cases,
                                              (int)(sizeof k_cases / sizeof k_cases[0]) };
