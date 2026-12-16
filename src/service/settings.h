/* User settings (docs/04 §4.11.2): a small JSON-with-comments file in the
 * per-user configuration directory. Today it carries the two image choices
 * (whether remote pictures may be downloaded once into the local cache, and
 * where that cache lives) and the timed autosave interval. Unknown keys are
 * ignored so a newer file still opens in an older build; a missing file means
 * the defaults.
 */
#ifndef YAMD_SERVICE_SETTINGS_H
#define YAMD_SERVICE_SETTINGS_H

#include <stddef.h>

typedef struct yamd_settings {
    /* Download remote http(s) images once into the local cache. Defaults to
     * on (the behaviour the window shipped with when remote caching was
     * accepted); `false` in config.jsonc turns every remote fetch off. */
    int remote_images;
    /* Directory for cached remote images. Empty means the built-in per-user
     * cache directory. `~` and %VAR% / $VAR are expanded on load; a relative
     * path is resolved against the configuration file's directory. */
    char cache_dir[1024];
    /* Timed autosave interval in seconds (FR-FILE-005). 0 turns it off; the
     * default is 300 (five minutes). Recovery snapshots are separate and are
     * always on. */
    int auto_save_interval;
} yamd_settings;

/* Defaults: remote caching on, built-in cache directory, autosave every 300
 * seconds. */
void yamd_settings_defaults(yamd_settings *settings);

/* The per-user config.jsonc path (honours YAMD_CONFIG when set). Returns 0
 * when no path could be formed. */
int yamd_settings_default_path(char *out, size_t cap);

/* Reads `path`. Returns 1 when the file was parsed or did not exist (the
 * defaults are then in effect); 0 when the file exists but is malformed, in
 * which case the defaults also remain. */
int yamd_settings_load(yamd_settings *settings, const char *path);

/* Resolves the default path and loads it. Returns the load result. */
int yamd_settings_load_default(yamd_settings *settings);

/* Writes `settings` as JSON to `path`, creating its directory. Unknown keys
 * already in the file are not preserved; this is the small first settings
 * file for the two image options. Returns 1 on success. */
int yamd_settings_save(const yamd_settings *settings, const char *path);

#endif /* YAMD_SERVICE_SETTINGS_H */
