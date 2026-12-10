/* A document built from a Markdown string without touching the disk
 * (docs/06 §6.3.2 "文档夹具"), and the state export that lets a case compare
 * a whole document at once (§6.3.2 "状态导出").
 */
#ifndef YAMD_TESTS_FIXTURE_DOC_H
#define YAMD_TESTS_FIXTURE_DOC_H

#include <stddef.h>

#include "core/doc.h"

/* Builds a document from UTF-8 text. Returns false when the text is not
 * valid UTF-8. */
int yamd_fixture_doc_from(yamd_doc *doc, const char *text);
/* Frees it. */
void yamd_fixture_doc_dispose(yamd_doc *doc);

/* Writes the buffer, the caret, the selection, the modified flag and the
 * newline style as one line, for comparison failure messages. */
const char *yamd_fixture_doc_state(const yamd_doc *doc);

#endif /* YAMD_TESTS_FIXTURE_DOC_H */
