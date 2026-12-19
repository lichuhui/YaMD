/* Internal HTML/XHTML -> Markdown converter (FR-IO-006): used by the direct
 * HTML import and by the ePub chapter importer. Not part of the public app
 * API; `service/import.h` dispatches to it. */
#ifndef YAMD_SERVICE_IMPORT_HTML_H
#define YAMD_SERVICE_IMPORT_HTML_H

#include <stddef.h>

/* Converts an HTML/XHTML document or fragment to Markdown. Returns 1 on
 * success with a malloc'd NUL-terminated result in `*out`/`*out_len`, 0 on
 * invalid arguments or out of memory. */
int yamd_import_html_to_markdown(const char *html, size_t len, char **out, size_t *out_len,
                                 char *err, size_t err_cap);

#endif /* YAMD_SERVICE_IMPORT_HTML_H */
