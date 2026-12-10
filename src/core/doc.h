/* The document model's M0 slice: a UTF-8 buffer with a cursor and a selection,
 * edits expressed as transactions so that save and undo agree (docs/04 §4.4.1,
 * §4.4.6, §4.4.7). The rest of the model arrives in M1.
 */
#ifndef YAMD_CORE_DOC_H
#define YAMD_CORE_DOC_H

#include <stddef.h>
#include <stdint.h>

typedef enum yamd_eol {
    YAMD_EOL_LF = 0,     /* \n */
    YAMD_EOL_CRLF,       /* \r\n */
    YAMD_EOL_CR          /* \r */
} yamd_eol;

typedef struct yamd_doc {
    char *buf;           /* UTF-8, no BOM */
    size_t len;
    size_t cap;
    size_t caret;        /* byte offset; always a character boundary */
    size_t anchor;       /* the other end of the selection; == caret when none */
    int modified;        /* changed since the last save */
    int bom;             /* the file had a byte order mark */
    yamd_eol eol;        /* the file's newline style, preserved on save */
    char *path;          /* absolute path, or NULL for a new document */
} yamd_doc;

void yamd_doc_init(yamd_doc *doc);
void yamd_doc_free(yamd_doc *doc);

/* Replaces the buffer, as opening a file does. The caret goes to the start. */
int yamd_doc_set_text(yamd_doc *doc, const char *text, size_t len);

/* Inserts UTF-8 text at the caret and puts the caret after it. Returns false,
 * leaving the document untouched, when the text is not valid UTF-8. */
int yamd_doc_insert(yamd_doc *doc, const char *text, size_t len);

/* Deletes the selection, or the character before the caret when there is no
 * selection. Returns false when there is nothing to delete. */
int yamd_doc_backspace(yamd_doc *doc);

/* Moves the caret one character left, dropping any selection. */
void yamd_doc_left(yamd_doc *doc);
/* Moves the caret to the end of the buffer. */
void yamd_doc_to_end(yamd_doc *doc);

/* True when the selection is non-empty. */
int yamd_doc_has_selection(const yamd_doc *doc);

/* Sets the path (copied) and clears the modified flag. */
int yamd_doc_set_path(yamd_doc *doc, const char *path);

#endif /* YAMD_CORE_DOC_H */
