/* Clipboard multi-format conversion (FR-CLIP-001, FR-CLIP-002, FR-CLIP-003,
 * FR-TBL-007). Pure string/byte conversion with no platform or UI dependencies;
 * Windows CF_HTML wrapping/parsing is byte-exact and lives here too so it can be
 * unit-tested on every platform. Belongs to `yamd_core`.
 *
 * Memory convention: every string returned through an `out_*` parameter is
 * heap-allocated with `malloc` and owned by the caller, who releases it with
 * `free`. On failure (return 0) all non-NULL `out_*` parameters are set to NULL
 * (and `*out_len` to 0). Length outputs exclude the terminating NUL byte.
 */
#ifndef YAMD_SERVICE_CLIPBOARD_HTML_H
#define YAMD_SERVICE_CLIPBOARD_HTML_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Converts a Markdown fragment to a safe HTML fragment and (optionally) RTF.
 *
 * `out_html` (required, non-NULL) receives a fragment body with no `<html>` or
 * `<body>` wrapper and no `<nav class="outline">`. Rendering uses Typora parser
 * options and `yamd_md_render_html_export`, so raw HTML (e.g. `<script>`) is
 * escaped and unsafe URL schemes are neutralised (NFR-SEC-004).
 *
 * `out_rtf` may be NULL if the caller does not want RTF. When non-NULL it
 * receives a NUL-terminated ASCII RTF string (`yamd_export_rtf`); if RTF export
 * fails but HTML succeeds, the function still returns 1 and leaves `*out_rtf`
 * as NULL (RTF is an additional clipboard format).
 *
 * `md == NULL` is only allowed when `len == 0` (produces empty HTML `""` and a
 * minimal RTF document). `out_html` or `out_len` NULL, or `md == NULL && len > 0`,
 * returns 0. */
int yamd_clipboard_markdown_to_html(const char *md, size_t len, char **out_html,
                                   size_t *out_len, char **out_rtf);

/* Converts clipboard HTML (fragment or full CF_HTML payload body) to Markdown
 * via `yamd_import_html_to_markdown`.
 *
 * Before parsing, `<head ...>...</head>`, `<style ...>...</style>` and
 * `<script ...>...</script>` ranges are removed with a bounded, case-insensitive
 * scan that checks tag-name boundaries (so `<header>` is kept). If an opening
 * tag lacks `>` or its closing tag is missing, the remaining input is passed
 * through unmodified rather than truncated destructively.
 *
 * Output whitespace rule: leading and trailing ASCII whitespace of the
 * converted Markdown is stripped; internal line breaks, blank lines and table
 * row line breaks are preserved. A non-empty result ends with exactly one
 * trailing `\n` (included in `*out_len`); an empty result is `""` with
 * `*out_len == 0` and still returns 1. */
int yamd_clipboard_html_to_markdown(const char *html, size_t len, char **out_md,
                                   size_t *out_len);

/* Wraps an HTML fragment into a Windows CF_HTML byte stream using CRLF lines:
 *   Version:0.9\r\n
 *   StartHTML:...\r\n EndHTML:...\r\n StartFragment:...\r\n EndFragment:...\r\n
 *   <html>\r\n<body>\r\n<!--StartFragment-->...<!--EndFragment-->\r\n</body>\r\n</html>\r\n
 * All four offsets are byte offsets from the start of the returned buffer:
 * StartHTML at `<html>`, EndHTML just past `</html>\r\n`, StartFragment just past
 * `<!--StartFragment-->`, EndFragment just before `<!--EndFragment-->`.
 * The allocation has an extra byte `(*out)[*out_len] == '\0'` for convenience;
 * `*out_len` itself is the exact CF_HTML byte length. `fragment == NULL` is only
 * allowed when `frag_len == 0`. */
int yamd_cf_html_wrap(const char *fragment, size_t frag_len, char **out,
                      size_t *out_len);

/* Extracts the HTML fragment from a CF_HTML byte stream into a NUL-terminated
 * malloc'd string (length in `*out_frag_len`). Never reads past `len` bytes;
 * scanning stops at the first NUL byte inside the buffer (handles trailing NUL
 * and oversized clipboard allocations), and a leading UTF-8 BOM is ignored.
 *
 * Extraction strategy, in order:
 *  1. `StartFragment:` / `EndFragment:` header fields at header line starts
 *     (digits only, offsets in [0, n], start <= end), indexed from byte 0 of the
 *     stream.
 *  2. `<!--StartFragment-->` ... `<!--EndFragment-->` markers, when header
 *     fields are missing or invalid.
 *  3. `<body ...>` ... `</body>` inner content (case-insensitive, tag-name
 *     boundary checked), when neither headers nor markers apply.
 *  4. The entire input (from after a leading BOM up to the first NUL byte),
 *     treated as an HTML fragment.
 * In all cases a UTF-8 BOM immediately at the start of the extracted slice is
 * stripped. Returns 1 on success (an empty fragment is valid, `""` and 0),
 * 0 on invalid arguments or out of memory. */
int yamd_cf_html_extract(const char *data, size_t len, char **out_frag,
                         size_t *out_frag_len);

/* Returns non-zero when `md` contains a GFM pipe-table delimiter row (e.g.
 * `| --- | --- |`) on a line immediately following a non-blank line that
 * contains `|`. Bounded by `len` (also stops at the first NUL). */
int yamd_cf_html_is_html_table_md(const char *md, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_SERVICE_CLIPBOARD_HTML_H */
