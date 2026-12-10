#include "core/doc.h"
#include "core/utf8.h"

#include <stdlib.h>
#include <string.h>

static char *dup_range(const char *s, size_t n) {
    char *out = (char *)malloc(n + 1);
    if (!out) return NULL;
    if (n) memcpy(out, s, n);
    out[n] = '\0';
    return out;
}

void yamd_doc_init(yamd_doc *doc) {
    memset(doc, 0, sizeof *doc);
    doc->eol = YAMD_EOL_LF;
}

void yamd_doc_free(yamd_doc *doc) {
    free(doc->buf);
    free(doc->path);
    memset(doc, 0, sizeof *doc);
}

static int reserve(yamd_doc *doc, size_t need) {
    char *buf;
    size_t cap;
    if (need + 1 <= doc->cap) return 1;
    cap = doc->cap ? doc->cap : 64;
    while (cap < need + 1) cap *= 2;
    buf = (char *)realloc(doc->buf, cap);
    if (!buf) return 0;
    doc->buf = buf;
    doc->cap = cap;
    return 1;
}

int yamd_doc_set_text(yamd_doc *doc, const char *text, size_t len) {
    if (!yamd_utf8_valid(text, len)) return 0;
    if (!reserve(doc, len)) return 0;
    if (len) memcpy(doc->buf, text, len);
    doc->buf[len] = '\0';
    doc->len = len;
    doc->caret = 0;
    doc->anchor = 0;
    doc->modified = 0;
    return 1;
}

static void clamp_caret(yamd_doc *doc, size_t at) {
    if (at > doc->len) at = doc->len;
    /* Step back to a character boundary: the caret never sits inside a character. */
    while (at > 0 && at < doc->len && ((unsigned char)doc->buf[at] & 0xC0) == 0x80) at--;
    doc->caret = at;
}

static int replace_range(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len) {
    size_t tail;
    if (start > doc->len) start = doc->len;
    if (end > doc->len) end = doc->len;
    if (end < start) return 0;
    if (!reserve(doc, doc->len - (end - start) + len)) return 0;
    tail = doc->len - end;
    if (tail) memmove(doc->buf + start + len, doc->buf + end, tail);
    if (len) memcpy(doc->buf + start, text, len);
    doc->len = doc->len - (end - start) + len;
    doc->buf[doc->len] = '\0';
    doc->caret = start + len;
    doc->anchor = doc->caret;
    doc->modified = 1;
    return 1;
}

int yamd_doc_insert(yamd_doc *doc, const char *text, size_t len) {
    size_t start = doc->caret, end = doc->anchor;
    if (!yamd_utf8_valid(text, len)) return 0;
    if (start > end) { size_t t = start; start = end; end = t; }
    return replace_range(doc, start, end, text, len);
}

int yamd_doc_backspace(yamd_doc *doc) {
    size_t start = doc->caret, end = doc->anchor;
    if (start > end) { size_t t = start; start = end; end = t; }
    if (start != end) return replace_range(doc, start, end, NULL, 0);
    if (doc->caret == 0) return 0;
    {
        int n = yamd_utf8_prev(doc->buf, doc->len, doc->caret);
        return replace_range(doc, doc->caret - (size_t)n, doc->caret, NULL, 0);
    }
}

void yamd_doc_left(yamd_doc *doc) {
    if (yamd_doc_has_selection(doc)) {
        size_t start = doc->caret < doc->anchor ? doc->caret : doc->anchor;
        doc->caret = doc->anchor = start;
        return;
    }
    if (doc->caret == 0) return;
    {
        int n = yamd_utf8_prev(doc->buf, doc->len, doc->caret);
        clamp_caret(doc, doc->caret - (size_t)n);
        doc->anchor = doc->caret;
    }
}

void yamd_doc_to_end(yamd_doc *doc) {
    doc->caret = doc->len;
    doc->anchor = doc->len;
}

int yamd_doc_has_selection(const yamd_doc *doc) {
    return doc->caret != doc->anchor;
}

int yamd_doc_set_path(yamd_doc *doc, const char *path) {
    char *copy = NULL;
    if (path) {
        copy = dup_range(path, strlen(path));
        if (!copy) return 0;
    }
    free(doc->path);
    doc->path = copy;
    return 1;
}
