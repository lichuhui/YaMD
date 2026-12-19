/* Internal LaTeX -> Markdown converter (FR-IO-006). */
#ifndef YAMD_SERVICE_IMPORT_LATEX_H
#define YAMD_SERVICE_IMPORT_LATEX_H

#include <stddef.h>

int yamd_import_latex_to_markdown(const char *tex, size_t len, char **out, size_t *out_len,
                                  char *err, size_t err_cap);

#endif /* YAMD_SERVICE_IMPORT_LATEX_H */
