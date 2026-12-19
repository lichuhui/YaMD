/* Internal MediaWiki wikitext -> Markdown converter (1.x import). */
#ifndef YAMD_SERVICE_IMPORT_MEDIAWIKI_H
#define YAMD_SERVICE_IMPORT_MEDIAWIKI_H

#include <stddef.h>

int yamd_import_mediawiki_to_markdown(const char *text, size_t len, char **out, size_t *out_len,
                                      char *err, size_t err_cap);

#endif /* YAMD_SERVICE_IMPORT_MEDIAWIKI_H */
