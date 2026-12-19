/* Internal ePub (EPUB 3/2 container) -> Markdown converter (FR-IO-006). */
#ifndef YAMD_SERVICE_IMPORT_EPUB_H
#define YAMD_SERVICE_IMPORT_EPUB_H

#include <stddef.h>

int yamd_import_epub_to_markdown(const unsigned char *data, size_t len, char **out,
                                 size_t *out_len, char *err, size_t err_cap);

#endif /* YAMD_SERVICE_IMPORT_EPUB_H */
