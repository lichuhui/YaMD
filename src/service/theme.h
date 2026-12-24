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

#ifdef __cplusplus
}
#endif

#endif /* YAMD_SERVICE_THEME_H */
