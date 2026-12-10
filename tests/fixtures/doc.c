#include "fixture_doc.h"

#include <stdio.h>
#include <string.h>

int yamd_fixture_doc_from(yamd_doc *doc, const char *text) {
    yamd_doc_init(doc);
    if (!yamd_doc_set_text(doc, text, strlen(text))) {
        yamd_doc_free(doc);
        return 0;
    }
    return 1;
}

void yamd_fixture_doc_dispose(yamd_doc *doc) {
    yamd_doc_free(doc);
}

const char *yamd_fixture_doc_state(const yamd_doc *doc) {
    static char buf[1024];
    snprintf(buf, sizeof buf,
             "len=%zu caret=%zu anchor=%zu modified=%d eol=%d text=\"%.400s\"",
             doc->len, doc->caret, doc->anchor, doc->modified, (int)doc->eol,
             doc->buf ? doc->buf : "");
    return buf;
}
