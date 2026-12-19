/* Internal OPML -> Markdown converter (FR-IO-006). */
#ifndef YAMD_SERVICE_IMPORT_OPML_H
#define YAMD_SERVICE_IMPORT_OPML_H

#include <stddef.h>

int yamd_import_opml_to_markdown(const char *opml, size_t len, char **out, size_t *out_len,
                                 char *err, size_t err_cap);

#endif /* YAMD_SERVICE_IMPORT_OPML_H */
