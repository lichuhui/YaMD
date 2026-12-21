/* Interface language (FR-PREF-003, docs/03 §3.12, docs/04 §4.11.1/4.11.3).
 *
 * Every piece of interface text goes through yamd_i18n_tr(): the English
 * source string is the message id, and the active language maps it to its
 * translation. English is built in as the identity table, Simplified Chinese
 * is built in beside it, and any number of further languages can be dropped
 * into `<config dir>/lang/<id>.json` as language packs (docs/04 §4.11.1):
 *
 *     {
 *       "id": "zh-TW",
 *       "name": "繁體中文",
 *       "strings": { "File": "檔案", ... }
 *     }
 *
 * A missing translation falls back to the English source string, so a
 * partial pack is valid. Language packs are read-only data: no code runs and
 * an invalid or duplicate pack is skipped.
 */
#ifndef YAMD_SERVICE_I18N_H
#define YAMD_SERVICE_I18N_H

#include <stddef.h>

/* Maximum id bytes including the terminator ("zh-CN"). */
#define YAMD_I18N_ID_MAX 32
/* Maximum number of selectable languages: the two built-ins plus packs. */
#define YAMD_I18N_MAX_LANGUAGES 64

/* Resets the language registry to the built-in languages (English active)
 * and frees any language packs loaded before. */
void yamd_i18n_init(void);

/* Frees loaded language packs. Calling yamd_i18n_init() afterwards (or
 * instead) restores the built-ins. */
void yamd_i18n_shutdown(void);

/* Scans `<dir of config_path>/lang/<id>.json` and registers every valid,
 * non-duplicate pack. `config_path` is the path of config.jsonc; a missing
 * lang directory is not an error. Returns the number of packs registered. */
int yamd_i18n_load_packs(const char *config_path);

/* The id and native display name ("English", "简体中文", pack name) of the
 * language at `index` in registry order (built-ins first). NULL when out of
 * range. */
int yamd_i18n_language_count(void);
const char *yamd_i18n_language_id(int index);
const char *yamd_i18n_language_name(int index);

/* Index of `id`, or -1. Ids are compared exactly. */
int yamd_i18n_find_language(const char *id);
int yamd_i18n_has_language(const char *id);

/* Makes `id` the active language. Returns 1 on success; an unknown id leaves
 * the current language in place and returns 0. */
int yamd_i18n_set_language(const char *id);

/* The active language id ("en" by default). Never NULL. */
const char *yamd_i18n_language(void);

/* Maps a locale tag such as "zh_CN.UTF-8", "de-DE" or "zh-Hant-TW" to the id
 * of an installed language, or NULL when no installed language matches.
 * Matching is case-insensitive; a region falls back to its base language and
 * then to any installed language with the same base. Chinese locales map to
 * zh-CN unless a pack for zh-TW/zh-HK/zh-MO/zh-Hant is installed; "C" and
 * "POSIX" match nothing. */
const char *yamd_i18n_match_locale(const char *locale);

/* The language the current system uses: the YAMD_LANG environment override
 * when set, otherwise the OS interface language (Windows UI language, or
 * LC_ALL / LC_MESSAGES / LANG elsewhere), resolved through
 * yamd_i18n_match_locale(). Falls back to "en" so the result is always a
 * registered language id. */
const char *yamd_i18n_system_language(void);

/* Translates an English source string in the active language. When the
 * string has no entry in the active language (or the active language is
 * English) the source string itself is returned. The returned pointer is
 * static or owned by the language table; never free it. */
const char *yamd_i18n_tr(const char *msgid);

/* Translates a service error format string. The literal "cancelled" is a
 * sentinel the shell compares against; it is returned untranslated. */
const char *yamd_i18n_tr_error(const char *fmt);

/* Shorthand used at call sites. */
#define YAMD_T(s) yamd_i18n_tr(s)
#define YAMD_TE(s) yamd_i18n_tr_error(s)

#endif /* YAMD_SERVICE_I18N_H */
