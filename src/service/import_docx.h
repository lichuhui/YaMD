/* Internal DOCX (WordprocessingML) -> Markdown converter (FR-IO-006). */
#ifndef YAMD_SERVICE_IMPORT_DOCX_H
#define YAMD_SERVICE_IMPORT_DOCX_H

#include <stddef.h>

int yamd_import_docx_to_markdown(const unsigned char *data, size_t len, char **out,
                                 size_t *out_len, char *err, size_t err_cap);

#endif /* YAMD_SERVICE_IMPORT_DOCX_H */
