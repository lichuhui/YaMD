"""Mutations for round 143: the default interface language follows the current
system (locale mapping, YAMD_LANG override, OS UI language, pack selection,
and system-language fallback when no language is saved or the saved one is
unknown). Targeted by TC-I18N-001 and TC-PREF-005."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

I18N = "src/service/i18n.c"
SETTINGS = "src/service/settings.c"
APP = "src/shell/app.c"
FILES = [I18N, SETTINGS, APP]
CI = "TC-I18N-001"
CP = "TC-PREF-005"

MUTATIONS = [
    ('fold_identity', I18N,
     "    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;",
     "    return c;",
     CI, 'locale matching becomes case-sensitive'),
    ('normalize_no_underscore', I18N,
     "        if (c == '_') c = '-';",
     "        (void)c;",
     CI, 'an underscore in a locale tag is not turned into a hyphen'),
    ('normalize_keeps_encoding', I18N,
     "    for (p = locale; *p && *p != '.' && *p != '@'; p++) {",
     "    for (p = locale; *p && *p != '@'; p++) {",
     CI, 'the encoding suffix (.UTF-8) is not stripped from a locale tag'),
    ('zh_trad_lost', I18N,
     "            trad = 1;",
     "            trad = 0;",
     CI, 'Traditional Chinese locales never pick an installed Traditional pack'),
    ('zh_simplified_lost', I18N,
     '        hit = i18n_find_ci("zh-CN");',
     '        hit = NULL;',
     CI, 'a Simplified Chinese locale no longer maps to built-in zh-CN'),
    ('same_base_ignores_region', I18N,
     "    while (id[n] && id[n] != '-' && id[n] != '_') n++;",
     "    while (id[n]) n++;",
     CI, 'a regional locale cannot fall back to a pack sharing its base language'),
    ('same_base_lost', I18N,
     '''    for (i = 0; i < (size_t)g_lang_count; i++)
        if (i18n_same_base(g_langs[i].id, base)) return g_langs[i].id;
    return NULL;''',
     '''    return NULL;''',
     CI, 'no installed language is matched by base language at all'),
    ('sys_no_override', I18N,
     '''    if (override && override[0]) {
        hit = yamd_i18n_match_locale(override);
        return hit ? hit : "en";
    }''',
     '''    if (override && override[0]) {
        return "en";
    }''',
     CI, 'the YAMD_LANG override is ignored and reports English'),
    ('sys_override_unknown_zh', I18N,
     '        return hit ? hit : "en";',
     '        return hit ? hit : "zh-CN";',
     CI, 'an unmapped YAMD_LANG override falls back to Chinese instead of English'),
    ('settings_default_en', SETTINGS,
     '''    snprintf(settings->ui_language, sizeof settings->ui_language, "%s",
             yamd_i18n_system_language());''',
     '''    snprintf(settings->ui_language, sizeof settings->ui_language, "%s",
             "en");''',
     CI, 'default settings no longer take the system language'),
    ('app_packs_after_settings', APP,
     '''    yamd_i18n_init();
    if (app->settings_path[0]) (void)yamd_i18n_load_packs(app->settings_path);
    if (app->settings_path[0]) (void)yamd_settings_load(&app->settings, app->settings_path);''',
     '''    yamd_i18n_init();
    if (app->settings_path[0]) (void)yamd_settings_load(&app->settings, app->settings_path);
    if (app->settings_path[0]) (void)yamd_i18n_load_packs(app->settings_path);''',
     CP, 'settings defaults resolve the system language before language packs load'),
    ('app_unknown_fallback_en', APP,
     '''    if (!yamd_i18n_has_language(app->settings.ui_language)) {
        snprintf(app->settings.ui_language, sizeof app->settings.ui_language, "%s",
                 yamd_i18n_system_language());
    }''',
     '''    if (!yamd_i18n_has_language(app->settings.ui_language)) {
        snprintf(app->settings.ui_language, sizeof app->settings.ui_language, "%s",
                 "en");
    }''',
     CP, 'an unknown saved language falls back to English instead of the system language'),
    ('app_no_fallback_block', APP,
     '''    if (!yamd_i18n_has_language(app->settings.ui_language)) {
        snprintf(app->settings.ui_language, sizeof app->settings.ui_language, "%s",
                 yamd_i18n_system_language());
    }''',
     '''    (void)0;''',
     CP, 'an unknown saved language is left in settings without any fallback'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
