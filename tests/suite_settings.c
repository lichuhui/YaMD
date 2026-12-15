/* Settings cases: the JSON-with-comments config file for image options
 * (TC-CFG-001) and the window applying/toggling/saving them (TC-CFG-002). */
#include "test.h"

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

static const yamd_test_case k_cases[] = {
    { "TC-CFG-001", "配置读写：JSONC 注释/尾逗号/转义、缓存目录相对与环境变量展开、坏文件回退默认", 4,
      case_settings_file },
    { "TC-CFG-002", "图片设置：启动加载配置、菜单开关远程图片并保存、缓存目录选择生效并保存", 4,
      case_app_settings }
};

const yamd_test_suite yamd_suite_settings = { "settings", k_cases,
                                              (int)(sizeof k_cases / sizeof k_cases[0]) };
