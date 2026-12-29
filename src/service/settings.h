/* User settings (docs/04 §4.11.2): a small JSON-with-comments file in the
 * per-user configuration directory. It carries the Preferences pages: general
 * (session restore), appearance (dark theme, body font size, status bar),
 * editor (default line ending), Markdown (code highlighting, strict mode),
 * files (timed autosave interval) and images (insert rule, upload command,
 * remote cache). Unknown keys are ignored so a newer file still opens in an
 * older build; a missing file means the defaults.
 */
#ifndef YAMD_SERVICE_SETTINGS_H
#define YAMD_SERVICE_SETTINGS_H

#include "service/io.h"

#include <stddef.h>

/* What happens to a local picture when it is inserted (FR-IMG-002/008). */
typedef enum yamd_image_insert_rule {
    YAMD_IMAGE_KEEP = 0, /* keep the picture where it is and link to it */
    YAMD_IMAGE_COPY,     /* copy it into the configured folder and link there */
    YAMD_IMAGE_UPLOAD    /* run the upload command and link to its output */
} yamd_image_insert_rule;

/* Built-in parameter presets for image upload tools (FR-IMG-008). Every tool
 * speaks the same custom-command protocol: the command runs with the image
 * path appended as its last argument and its first stdout line is the URL.
 * `Custom` stores whatever command the user typed; the others fill a default
 * command line for that tool. */
typedef enum yamd_upload_preset {
    YAMD_UPLOAD_PRESET_CUSTOM = 0,
    YAMD_UPLOAD_PRESET_PICGO_CORE,
    YAMD_UPLOAD_PRESET_PICGO,
    YAMD_UPLOAD_PRESET_UPIC,
    YAMD_UPLOAD_PRESET_IPIC, /* built-in macOS URL-scheme bridge, no command */
    YAMD_UPLOAD_PRESET_COUNT
} yamd_upload_preset;

/* Body font size bounds in points (FR-UI-005, Appearance page). */
#define YAMD_FONT_SIZE_MIN 10
#define YAMD_FONT_SIZE_MAX 32
#define YAMD_FONT_SIZE_DEFAULT 16
/* Body text column width in points: 760pt is the recommended reading width
 * (~45 CJK characters or ~90 Latin characters per line at 16pt); the column
 * centers inside the canvas and falls back to full width on narrow windows. */
#define YAMD_CONTENT_WIDTH_MIN 360
#define YAMD_CONTENT_WIDTH_MAX 2000
#define YAMD_CONTENT_WIDTH_DEFAULT 760
/* Appearance page: body typeface family name (empty means the platform default). */
#define YAMD_FONT_FAMILY_MAX 128
#define YAMD_FONT_CHOICE_MAX 512

/* The body-font catalogue shown in Preferences > Appearance. Choice 0 is the
 * platform default and has an empty id. The remaining choices are the font
 * families installed in the platform font directories that have TrueType
 * outlines the renderer can draw; ids and labels are the family names, sorted
 * case-insensitively and not translated. */
int yamd_font_choice_count(void);
const char *yamd_font_choice_id(int index);
const char *yamd_font_choice_label(int index);
int yamd_font_choice_index(const char *id);
int yamd_font_choice_available(int index);
int yamd_font_choice_path(int index, char *out, size_t cap);
/* Largest timed autosave interval in seconds (Files page); 0 turns it off. */
#define YAMD_AUTOSAVE_MAX 86400
/* Longest code-block language token (FR-CODE-007); the buffer holds 64 bytes
 * including the terminator. */
#define YAMD_CODE_LANGUAGE_MAX 63
/* Longest interface language id (FR-PREF-003); the buffer holds 32 bytes
 * including the terminator ("zh-CN", "pt-BR", pack ids). */
#define YAMD_UI_LANGUAGE_MAX 32

/* Default newline style for new documents (Editor page). The values match
 * yamd_eol in core/doc.h. */
typedef enum yamd_default_eol {
    YAMD_DEFAULT_EOL_LF = 0,
    YAMD_DEFAULT_EOL_CRLF,
    YAMD_DEFAULT_EOL_CR
} yamd_default_eol;

/* The stored config name ("custom", "picgo-core", "picgo", "upic", "ipic"),
 * the human label shown in the panel, and the default command for a preset
 * (empty for Custom and for the built-in iPic bridge). The returned strings
 * are static. */
const char *yamd_upload_preset_name(int preset);
/* Returns the preset for a stored name, or -1 when it is not recognized. */
int yamd_upload_preset_from_name(const char *name);
const char *yamd_upload_preset_label(int preset);
const char *yamd_upload_preset_command(int preset);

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
    /* General: restore the previous session's tabs at startup (default on). */
    int restore_session;
    /* General: check for updates automatically when the window starts
     * (FR-SYS-005). Off by default; a newer release opens the update dialog. */
    int auto_update;
    /* General: interface language id (FR-PREF-003). By default the language
     * of the current system (see yamd_i18n_system_language(): YAMD_LANG or
     * the OS UI locale mapped to an installed language, English when nothing
     * matches); "zh-CN" and language packs in <config dir>/lang/<id>.json
     * expand the choice. A saved ui_language in config.jsonc overrides the
     * system default; an id that names no available language falls back to
     * the system language when applied. */
    char ui_language[YAMD_UI_LANGUAGE_MAX];
    /* Appearance: dark theme, base body font size in points (10..32, default
     * 16), body font family id (empty follows the platform default) and the
     * status bar. */
    int dark_mode;
    int font_size;
    char font_family[YAMD_FONT_FAMILY_MAX];
    int content_width;
    int show_status_bar;
    /* Appearance: the theme names used in light and dark mode (FR-UI-004,
     * FR-CODE-008). They name `<themes dir>/<name>.css` (and `<name>.user
     * .css`); defaults are "github" for light and "night" for dark. */
    char light_theme[64];
    char dark_theme[64];
    /* Editor: line ending for new documents (existing files keep their own). */
    int default_eol;
    /* Editor: auto-pair the two groups of characters (FR-WYS-017, docs/04
     * §4.11.2): brackets and quotes (`()[]{}'"`) and Markdown symbols
     * (`* ~ ` _` paired, with selections wrapped by `= $ ^` and the other
     * symmetric chars). Both default on. */
    int auto_pair_brackets;
    int auto_pair_markdown;
    /* Editor: smart punctuation on input (FR-WYS-021). Smart quotes turns
     * straight quotes into curly quotes; smart dashes turns -- into an en dash,
     * --- into an em dash and ... into an ellipsis. Both default off. */
    int smart_quotes;
    int smart_dashes;
    /* Markdown: syntax-highlight fenced code blocks (default on); strict mode
     * keeps GFM and disables the Typora dialect additions. */
    int code_highlight;
    int markdown_strict;
    /* Markdown: code block line numbers (default on), soft wrapping of long
     * code lines (default off), the default language for new fenced blocks and
     * the last language chosen in a code block's language field (FR-CODE-003/
     * 004/007). Empty strings mean "none"; a token has no control characters
     * or backticks. */
    int code_line_numbers;
    int code_wrap;
    char code_default_language[64];
    char code_last_language[64];
    /* Spelling (FR-FIND-005): Hunspell `.dic` path and whether underlines are
     * shown. Off until the user picks a dictionary in Preferences. */
    int spell_check;
    char spell_dictionary[1024];
    /* Image insertion (FR-IMG-002/008). Defaults: copy into an `assets`
     * folder beside the document, write a relative path, no `./` prefix, and
     * no upload command. `image_folder` is expanded on load like cache_dir;
     * a relative value is resolved against the configuration directory. When
     * it is empty the copy lands in "<document folder>/assets". */
    int image_insert_rule;
    char image_folder[1024];
    int image_path_relative;
    int image_path_dot_prefix;
    char image_upload_command[1024];
    /* The tool preset that supplied the default command (FR-IMG-008). */
    int image_upload_preset;
    /* NFR-SEC-003: the upload command runs only after the user has confirmed
     * the complete command line once; the flag persists in config.jsonc. */
    int image_upload_confirmed;
    /* Export (FR-IO-002/008): the format and options of the last successful
     * export. The Export dialog starts from them and "Export with last
     * settings" reuses them; see service/io.h for the fields. */
    yamd_export_options export_opts;
    /* Default export folder (Preferences Export page). Empty means beside the
     * document. Expanded like cache_dir on load (`~`, %VAR%, $VAR; relative
     * against the configuration directory). "Export with last settings" writes
     * here directly and the save picker starts here. */
    char export_dir[1024];
    /* Export (FR-IO-007, docs/04 §4.11.3): command template for the external
     * command export; `{input}`, `{output}` and `{dir}` stand for the quoted
     * Markdown snapshot, output file and document folder. Empty disables the
     * feature. NFR-SEC-003: the command runs only after the complete command
     * line has been confirmed once; the flag persists in config.jsonc. */
    char export_command[1024];
    int export_command_confirmed;
    /* Custom export menu (FR-IO-010): item order, visibility and custom
     * labels; shortcuts are the export-* commands in keybindings.jsonc. */
    yamd_export_menu export_menu;
    /* FR-MATH-002: `$...$` inline math is off by default (Typora default);
     * `\(...\)` and `\[...\]` delimiters have an independent switch. */
    int markdown_inline_math;
    int math_paren;
    /* FR-MD-004: preserve single soft breaks and runs of spaces, set
     * separately for the editor view and for HTML export. */
    int edit_preserve_softbreak;
    int edit_preserve_spaces;
    int export_preserve_softbreak;
    int export_preserve_spaces;
    /* FR-WYS-018: Emoji completion popup after ':' (default on). */
    int emoji_autocomplete;
    /* FR-UI-007: floating formatting toolbar on text selection (default off). */
    int selection_toolbar;
    /* FR-FIND-004: reading speed in words per minute (50..2000). */
    int reading_wpm;
    /* FR-FILE-018: recent-files recording opt-out and persisted JSON. */
    int recent_save_history;
    char recent_files_json[16384];
} yamd_settings;

/* Defaults: remote caching on, built-in cache directory, autosave every 300
 * seconds. */
void yamd_settings_defaults(yamd_settings *settings);

/* Trims surrounding spaces/tabs of an interface language id into `out` and
 * rejects values that cannot name a language: empty, longer than the field,
 * or characters outside [A-Za-z0-9_.-]. Returns 1 when valid. */
int yamd_settings_clean_ui_language(const char *raw, char *out, size_t cap);

/* Trims surrounding spaces/tabs of a theme name into `out` and rejects values
 * that cannot be a file base name inside the themes directory: empty, control
 * characters, path separators, Windows-reserved characters or "..". Returns 1
 * when the name is valid. */
int yamd_settings_clean_theme_name(const char *raw, char *out, size_t cap);

/* Trims surrounding spaces/tabs of a code-block language token into `out`
 * (cap includes the terminator), rejecting control characters and backticks.
 * An empty token is valid (means no language). Returns 1 on success, 0 when
 * invalid or too long. */
int yamd_settings_clean_language(const char *raw, char *out, size_t cap);

/* The per-user config.jsonc path (honours YAMD_CONFIG when set). Returns 0
 * when no path could be formed. */
int yamd_settings_default_path(char *out, size_t cap);

/* Resolves a user-entered export folder the way loading config.jsonc does:
 * trims nothing (callers trim first), expands `~`, %VAR% and $VAR and resolves
 * a relative path against the directory of `config_path`. An empty value
 * produces an empty string. Returns 1 on success. */
int yamd_settings_resolve_export_dir(const char *raw, const char *config_path, char *out,
                                     size_t cap);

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
