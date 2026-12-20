"""Mutations for round 142: interface language (FR-PREF-003, TC-I18N-001 /
TC-PREF-005) - built-in tables, language pack loading/validation, ui_language
settings persistence, Preferences language selector and live switching."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

I18N = "src/service/i18n.c"
SETTINGS = "src/service/settings.c"
SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
FILES = [I18N, SETTINGS, SHELL, APP]
CI = "TC-I18N-001"
CP = "TC-PREF-005"

MUTATIONS = [
    ('tr_match_identity', I18N,
     '        if (cmp == 0) return lang->pairs[mid].dst;',
     '        if (cmp == 0) return msgid;',
     CI, 'a matching translation returns the English source string'),
    ('tr_missing_empty', I18N,
     '''    return msgid;
}

/* ---- language pack JSON reader''',
     '''    return "";
}

/* ---- language pack JSON reader''',
     CI, 'a missing translation returns empty instead of falling back to English'),
    ('set_unknown_ok', I18N,
     '''    if (index < 0) return 0;
    g_current = index;''',
     '''    if (index < 0) return 1;
    g_current = index;''',
     CI, 'setting an unknown language id reports success'),
    ('has_always', I18N,
     '''int yamd_i18n_has_language(const char *id) {
    return yamd_i18n_find_language(id) >= 0;
}''',
     '''int yamd_i18n_has_language(const char *id) {
    (void)id;
    return 1;
}''',
     CI, 'every language id is reported as installed'),
    ('bom_ignored', I18N,
     '''    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB &&
        (unsigned char)data[2] == 0xBF)
        j.at = 3;''',
     '''    (void)0;''',
     CI, 'a UTF-8 BOM before the pack object is not skipped'),
    ('dup_pack_allowed', I18N,
     '    if (g_lang_count >= YAMD_I18N_MAX_LANGUAGES || yamd_i18n_find_language(id) >= 0) {',
     '    if (g_lang_count >= YAMD_I18N_MAX_LANGUAGES) {',
     CI, 'a pack whose id is already registered is loaded again'),
    ('badid_allowed', I18N,
     "            if (!(isalnum(c) || c == '-' || c == '_' || c == '.')) goto done;",
     "            (void)c;",
     CI, 'a pack id with spaces or illegal characters is accepted'),
    ('load_ignores_language', SETTINGS,
     '''                snprintf(parsed.ui_language, sizeof parsed.ui_language, "%s", cleaned);''',
     '''                snprintf(parsed.ui_language, sizeof parsed.ui_language, "%s", "en");''',
     CI, 'loading config.jsonc always keeps English instead of the saved language'),
    ('save_writes_en', SETTINGS,
     '    if (ok) ok = settings_put_escaped(f, settings->ui_language);',
     '    if (ok) ok = settings_put_escaped(f, "en");',
     CI, 'saving config.jsonc writes "en" instead of the chosen language'),
    ('clean_allows_space', SETTINGS,
     "        if (!(isalnum(c) || c == '-' || c == '_' || c == '.')) return 0;",
     "        (void)c;",
     CI, 'ui_language cleaning accepts spaces and separators'),
    ('lang_select_noop', SHELL,
     '''        const char *id = yamd_i18n_language_id(idx);
        if (id) snprintf(shell->preferences_language, sizeof shell->preferences_language, "%s", id);''',
     '''        const char *id = yamd_i18n_language_id(idx);
        (void)id;''',
     CP, 'choosing a language in Preferences does not update the working field'),
    ('app_no_pack_load', APP,
     '    if (app->settings_path[0]) (void)yamd_i18n_load_packs(app->settings_path);',
     '    (void)0;',
     CP, 'language packs under <config dir>/lang are never loaded at startup'),
    ('app_no_lang_restore', APP,
     '''    (void)yamd_i18n_set_language(app->settings.ui_language);
    yamd_shell_set_export_menu(&app->shell, &app->settings.export_menu);''',
     '''    yamd_shell_set_export_menu(&app->shell, &app->settings.export_menu);''',
     CP, 'the saved ui_language is not applied when the app starts'),
    ('app_unknown_not_reset', APP,
     '''    if (!yamd_i18n_has_language(app->settings.ui_language)) {
        snprintf(app->settings.ui_language, sizeof app->settings.ui_language, "%s", "en");
    }''',
     '''    if (yamd_i18n_has_language(app->settings.ui_language)) {
        snprintf(app->settings.ui_language, sizeof app->settings.ui_language, "%s", "en");
    }''',
     CP, 'valid saved languages are reset to English instead of unknown ids'),
    ('app_apply_no_switch', APP,
     '''    app->settings = next;
    (void)yamd_i18n_set_language(app->settings.ui_language);
    yamd_app_title(app);''',
     '''    app->settings = next;
    yamd_app_title(app);''',
     CP, 'saving Preferences writes the language but does not switch the live UI'),
    ('app_apply_unknown_allowed', APP,
     '    if (!yamd_i18n_has_language(ui_lang)) {',
     "    if (!yamd_i18n_has_language(ui_lang) && ui_lang[0] == ' ') {",
     CP, 'Preferences accepts an unknown interface language id'),
    ('app_apply_no_lang_write', APP,
     '    snprintf(next.ui_language, sizeof next.ui_language, "%s", ui_lang);',
     '    snprintf(next.ui_language, sizeof next.ui_language, "%s", app->settings.ui_language);',
     CP, 'saving Preferences keeps the old ui_language in the candidate settings'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
