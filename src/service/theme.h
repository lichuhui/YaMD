/* Theme files and their code-colour cascade (FR-CODE-008, docs/04 §4.10.3/
 * §4.10.4). A theme is still the pure colour table of core/theme.h; this
 * module reads the CSS subset the user drops into the configuration
 * directory's `themes/` folder and overrides colour tokens on a copy of
 * that table:
 *
 *   - `<theme>.css`         the theme's own file
 *   - `base.user.css`       applies to every theme
 *   - `<theme>.user.css`    applies to this theme only
 *
 * Colour declarations on document selectors (`body`/`#write`, headings
 * `h1`-`h6`, `a`, `blockquote`, `code`, `.md-fences`, `.CodeMirror`, `th`/`td`,
 * `table`, `hr`, `::selection`) map to the matching document/code tokens, and
 * CodeMirror token classes (`.cm-keyword`, `.cm-comment`, `.cm-string`,
 * `.cm-number`, `.cm-atom`, `.cm-type`, plus `.code-*` spellings) map to the
 * syntax classes. Geometry/font-size/margin selectors' non-colour declarations,
 * `@import` and `@media` at-rules and other rules are skipped without error.
 *
 * Supported syntax: comments, rules, selector lists, `:root` custom properties
 * with `var()`, and colour values in hex, rgb()/rgba(), hsl()/hsla() and CSS
 * colour names. Malformed input never fails the load: unsupported pieces are
 * ignored. */
#ifndef YAMD_SERVICE_THEME_H
#define YAMD_SERVICE_THEME_H

#include "core/theme.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The built-in theme name a mode uses when no theme file overrides it:
 * "github" for light, "night" for dark (FR-UI-001). */
const char *yamd_theme_default_name(yamd_theme_kind kind);

/* Applies the supported colour declarations of one CSS-subset text to `theme`.
 * Returns the number of declarations applied (>= 0). */
int yamd_theme_apply_css(yamd_theme *theme, const char *css, size_t len);

/* Reads `path` and applies it. Returns declarations applied, or -1 when the
 * file cannot be read. */
int yamd_theme_apply_file(yamd_theme *theme, const char *path);

/* Applies the cascade for `theme_name` (NULL/empty: the default for the
 * theme's kind) inside `themes_dir`: `<name>.css`, `base.user.css`, then
 * `<name>.user.css`. Missing files are skipped; an unsafe name (containing a
 * path separator or "..") applies nothing. Returns total declarations
 * applied. */
int yamd_theme_load_cascade(yamd_theme *theme, const char *themes_dir,
                            const char *theme_name);

/* Derives `<config dir>/themes` from a config.jsonc path. Returns 1 on
 * success. */
int yamd_theme_dir_from_config(const char *config_path, char *out, size_t cap);

/* Reads the cascade files for `theme_name` inside `themes_dir` (`<name>.css`,
 * `base.user.css`, `<name>.user.css`) and concatenates the ones that exist,
 * separated by newlines, into a malloc'd NUL-terminated buffer (`*out`, length
 * in `*out_len`). Used by HTML export to embed the active theme's CSS. The
 * name must be a plain file base name. Returns 1 when at least one file was
 * read, 0 otherwise (no files, invalid name or arguments; *out is NULL). */
int yamd_theme_read_cascade(const char *themes_dir, const char *theme_name, char **out,
                            size_t *out_len);

/* ---- Theme CSS compatibility report (FR-UI-009) ---- */

/* Fixed capacity of the inline unapplied-detail array; extra details only
 * accumulate in `overflow_count` and never write past `items`. */
#define YAMD_THEME_COMPAT_REPORT_CAPACITY 128
#define YAMD_THEME_COMPAT_SELECTOR_MAX 128
#define YAMD_THEME_COMPAT_PROPERTY_MAX 64
#define YAMD_THEME_COMPAT_VALUE_MAX 128

typedef enum yamd_theme_compat_reason {
    YAMD_THEME_COMPAT_APPLIED = 0,          /* took effect (never stored in items[]) */
    YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR, /* selector maps to no theme token */
    YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY, /* property is not a supported colour property */
    YAMD_THEME_COMPAT_UNSUPPORTED_AT_RULE,  /* at-rule (`@import`, `@media`, ...) skipped whole */
    YAMD_THEME_COMPAT_INVALID_VALUE         /* value fails colour/var resolution */
} yamd_theme_compat_reason;

typedef struct yamd_theme_compat_item {
    char selector[YAMD_THEME_COMPAT_SELECTOR_MAX]; /* unmatched sub-selector, rule selector or
                                                    * at-rule header (trimmed, NUL-terminated) */
    char property[YAMD_THEME_COMPAT_PROPERTY_MAX]; /* lower-cased property or at-rule name */
    char value[YAMD_THEME_COMPAT_VALUE_MAX];       /* declaration value or at-rule prelude */
    yamd_theme_compat_reason reason;               /* cause of not taking effect */
    int line;                                      /* 1-based source line of the cause */
} yamd_theme_compat_item;

/*
 * Counting rules (identical acceptance to `yamd_theme_apply_css`, which shares
 * the same selector, property and colour-resolution helpers):
 * - `total_rules` = top-level style rules + skipped at-rules. The buckets
 *   `applied_rules` (>= 1 effective declaration, 0 ignored declarations and 0
 *   ignored sub-selectors), `partial_rules` (>= 1 effective declaration but
 *   some declaration or sub-selector ignored) and `not_applied_rules` (0
 *   effective declarations: includes every at-rule and empty rules) are
 *   mutually exclusive and sum to `total_rules`.
 * - `total_declarations` counts non-empty `property: value` pairs inside style
 *   rules (colon present and trimmed property and value non-empty; bare `;` and
 *   colon-less fragments are ignored just like the importer). Declarations
 *   inside skipped at-rule blocks are NOT counted. Always
 *   `applied_declarations + not_applied_declarations == total_declarations`.
 *   `applied_declarations` equals `yamd_theme_apply_css`'s return value plus
 *   the number of `:root` custom properties stored (0 difference when there
 *   are no `:root` custom properties).
 * - Supported colour properties (case-insensitive): `color`, `background`,
 *   `background-color`, `border-color`, `border-left-color`, `border-top-color`,
 *   `border-right-color`, `border-bottom-color`. Selector matching uses the
 *   last compound selector (`#write h1` == `h1`), class tokens (`.cm-keyword`,
 *   `.md-fences`, ...), document elements (`body`/`#write`, `h1`-`h6` for
 *   colour, `a` for colour, `code`/`tt`/`blockquote`/`mark`/`th`/`td`/`table`/
 *   `p`/`hr` as implemented by the importer) and `::selection` (background
 *   only). Comma-separated sub-selectors are judged individually.
 * - `:root` rules collect `--*` custom properties for `var()`; those variables
 *   take effect when stored (counted as applied) while direct colour
 *   declarations on `:root` are ignored (`UNSUPPORTED_SELECTOR`).
 * - `items[]` records unapplied details only: one per unmatched sub-selector
 *   of a supported-property declaration (`UNSUPPORTED_SELECTOR`), one per
 *   unsupported property (`UNSUPPORTED_PROPERTY`), one per invalid value on a
 *   matched selector (`INVALID_VALUE`), and one per skipped at-rule
 *   (`UNSUPPORTED_AT_RULE`, `property` is `"@import"`, `"@media"`, ...).
 *   `item_count + overflow_count` always equals `unsupported_selector_count +
 *   unsupported_property_count + invalid_value_count + at_rule_count`.
 */
typedef struct yamd_theme_compat_report {
    int total_rules;
    int applied_rules;
    int partial_rules;
    int not_applied_rules;
    int total_declarations;
    int applied_declarations;
    int not_applied_declarations;
    int unsupported_selector_count;
    int unsupported_property_count;
    int invalid_value_count;
    int at_rule_count;
    int import_count;
    int item_count;
    int overflow_count;
    yamd_theme_compat_item items[YAMD_THEME_COMPAT_REPORT_CAPACITY];
} yamd_theme_compat_report;

/* Zeroes `r`. NULL is a safe no-op. */
void yamd_theme_compat_report_init(yamd_theme_compat_report *r);

/* Analyses `css[0..len)` without modifying any theme. Returns 1 on success, 0
 * when `out` or `css` is NULL (`*out` is reset to all zeros whenever `out` is
 * non-NULL, including on failure). */
int yamd_theme_analyze_css(const char *css, size_t len, yamd_theme_compat_report *out);

/* Formats a multi-line human-readable summary plus every stored detail.
 * Returns the number of bytes that would have been written excluding the NUL
 * terminator (snprintf convention; 0 when `r` or `buf` is NULL). When
 * `buf != NULL` and `cap > 0`, `buf` is always NUL-terminated within `cap` and
 * safely truncated; the text is complete iff `(size_t)return < cap`. */
int yamd_theme_compat_report_format(const yamd_theme_compat_report *r, char *buf,
                                    size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_SERVICE_THEME_H */
