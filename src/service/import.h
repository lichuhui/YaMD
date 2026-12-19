/* Built-in document import (FR-IO-006, docs/06 §6.5.10).
 *
 * Converts DOCX, LaTeX, OPML, ePub, reStructuredText, Org, MediaWiki,
 * DokuWiki, Textile and HTML/XHTML files to Markdown in memory without
 * external tools. HTML files can also be opened directly through the app's
 * open path, and the other formats import into a new untitled Markdown
 * document. `yamd_import_markdown` handles bytes plus an explicit format;
 * `yamd_import_file` reads through the active file system and dispatches on
 * the file extension. */
#ifndef YAMD_SERVICE_IMPORT_H
#define YAMD_SERVICE_IMPORT_H

#include <stddef.h>

typedef enum yamd_import_format {
    YAMD_IMPORT_NONE = 0,
    YAMD_IMPORT_HTML,
    YAMD_IMPORT_DOCX,
    YAMD_IMPORT_LATEX,
    YAMD_IMPORT_OPML,
    YAMD_IMPORT_EPUB,
    YAMD_IMPORT_RST,
    YAMD_IMPORT_ORG,
    YAMD_IMPORT_MEDIAWIKI,
    YAMD_IMPORT_DOKUWIKI,
    YAMD_IMPORT_TEXTILE
} yamd_import_format;

/* Detects the supported import format from the path's extension (`.html`,
 * `.htm`, `.xhtml`, `.docx`, `.tex`, `.latex`, `.opml`, `.epub`, `.rst`,
 * `.rest`, `.org`, `.mediawiki`, `.wiki`, `.dokuwiki`, `.doku`, `.textile`,
 * ASCII case-insensitive). Returns YAMD_IMPORT_NONE for other paths. */
yamd_import_format yamd_import_format_for_path(const char *path);

/* Returns the file extension filter (semicolon-separated globs) and label for
 * the Open picker, or the stored name ("html", "docx", ...) of a format. */
const char *yamd_import_format_name(yamd_import_format format);
const char *yamd_import_format_label(yamd_import_format format);

/* Converts `data[0..len)` of the given format to Markdown. Returns 1 on
 * success with a malloc'd NUL-terminated buffer in `*out`/`*out_len`; returns
 * 0 with a message in `err` for invalid arguments, unsupported format or
 * malformed input. */
int yamd_import_markdown(const unsigned char *data, size_t len, yamd_import_format format,
                         char **out, size_t *out_len, char *err, size_t err_cap);

/* Reads `path` through the active file system, dispatches by extension and
 * converts it to Markdown. Returns 1 on success, 0 on failure with a message
 * in `err` (including an unsupported extension). */
int yamd_import_file(const char *path, char **out, size_t *out_len, char *err, size_t err_cap);

#endif /* YAMD_SERVICE_IMPORT_H */
