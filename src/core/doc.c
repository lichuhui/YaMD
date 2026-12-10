#include "core/doc.h"
#include "core/utf8.h"
#include "support/clock.h"

#include <stdlib.h>
#include <string.h>

/* Consecutive typing or deleting merges into one undo step when it arrives
 * within this window (docs/04 §4.4.7; TC-TXT-007 types at 100 ms intervals). */
#define YAMD_UNDO_MERGE_SECONDS 1.0

#define YAMD_MERGE_NONE 0
#define YAMD_MERGE_INSERT 1
#define YAMD_MERGE_BACKSPACE 2

typedef struct yamd_txn_edit {
    size_t start;          /* offset in the buffer before this edit */
    char *removed;         /* copy of the bytes the edit removed */
    size_t removed_len;
    char *inserted;        /* copy of the bytes the edit inserted */
    size_t inserted_len;
} yamd_txn_edit;

typedef struct yamd_txn {
    yamd_txn_edit *edits;
    size_t count, cap;
    size_t caret_before, anchor_before;
    size_t caret_after, anchor_after;
    double time;
    int merge_key;
    size_t bytes;          /* rough memory cost, for the history limit */
} yamd_txn;

typedef struct yamd_pending_edit {
    size_t start;
    char *removed;
    size_t removed_len;
    char *inserted;
    size_t inserted_len;
} yamd_pending_edit;

static char *dup_range(const char *s, size_t n) {
    char *out = (char *)malloc(n + 1);
    if (!out) return NULL;
    if (n) memcpy(out, s, n);
    out[n] = '\0';
    return out;
}

static char *copy_bytes(const char *s, size_t n) {
    char *out;
    if (n == 0) return NULL;
    out = (char *)malloc(n);
    if (out) memcpy(out, s, n);
    return out;
}

/* ---- undo transactions ---- */

static void txn_free(yamd_txn *t) {
    size_t i;
    if (!t) return;
    for (i = 0; i < t->count; i++) {
        free(t->edits[i].removed);
        free(t->edits[i].inserted);
    }
    free(t->edits);
    free(t);
}

static yamd_txn *txn_new(const yamd_doc *doc, int merge_key) {
    yamd_txn *t = (yamd_txn *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->caret_before = doc->caret;
    t->anchor_before = doc->anchor;
    t->time = yamd_clock_now();
    t->merge_key = merge_key;
    t->bytes = sizeof *t;
    return t;
}

static int txn_reserve(yamd_txn *t, size_t need) {
    size_t cap;
    yamd_txn_edit *edits;
    if (need <= t->cap) return 1;
    cap = t->cap ? t->cap : 4;
    while (cap < need) cap *= 2;
    edits = (yamd_txn_edit *)realloc(t->edits, cap * sizeof *edits);
    if (!edits) return 0;
    t->edits = edits;
    t->bytes += (cap - t->cap) * sizeof *edits;
    t->cap = cap;
    return 1;
}

static void txn_recount(yamd_txn *t) {
    size_t i, bytes = sizeof *t + t->cap * sizeof *t->edits;
    for (i = 0; i < t->count; i++)
        bytes += t->edits[i].removed_len + t->edits[i].inserted_len;
    t->bytes = bytes;
}

static int pending_prepare(yamd_pending_edit *p, const char *buf, size_t start, size_t end,
                           const char *text, size_t len) {
    memset(p, 0, sizeof *p);
    p->start = start;
    p->removed_len = end - start;
    p->inserted_len = len;
    if (p->removed_len) {
        p->removed = copy_bytes(buf + start, p->removed_len);
        if (!p->removed) return 0;
    }
    if (p->inserted_len) {
        p->inserted = copy_bytes(text, p->inserted_len);
        if (!p->inserted) {
            free(p->removed);
            p->removed = NULL;
            return 0;
        }
    }
    return 1;
}

static void pending_append(yamd_txn *t, const yamd_pending_edit *p) {
    yamd_txn_edit *e = &t->edits[t->count++];
    e->start = p->start;
    e->removed = p->removed;
    e->removed_len = p->removed_len;
    e->inserted = p->inserted;
    e->inserted_len = p->inserted_len;
    t->bytes += sizeof *e + e->removed_len + e->inserted_len;
}

static int reserve_txns(struct yamd_txn ***arr, size_t *cap, size_t need) {
    size_t c;
    struct yamd_txn **grown;
    if (need <= *cap) return 1;
    c = *cap ? *cap : 8;
    while (c < need) c *= 2;
    grown = (struct yamd_txn **)realloc(*arr, c * sizeof *grown);
    if (!grown) return 0;
    *arr = grown;
    *cap = c;
    return 1;
}

static void clear_redo(yamd_doc *doc) {
    size_t i;
    for (i = 0; i < doc->redo_count; i++) txn_free(doc->redo[i]);
    doc->redo_count = 0;
}

static void trim_undo(yamd_doc *doc) {
    while (doc->undo_count > 1 &&
           ((doc->undo_limit_steps && doc->undo_count > doc->undo_limit_steps) ||
            (doc->undo_limit_bytes && doc->undo_bytes > doc->undo_limit_bytes))) {
        yamd_txn *old = doc->undo[0];
        doc->undo_bytes -= old->bytes;
        txn_free(old);
        memmove(&doc->undo[0], &doc->undo[1], (doc->undo_count - 1) * sizeof *doc->undo);
        doc->undo_count--;
    }
}

static int push_undo(yamd_doc *doc, yamd_txn *t, int clear) {
    if (clear) clear_redo(doc);
    if (!reserve_txns(&doc->undo, &doc->undo_cap, doc->undo_count + 1)) return 0;
    doc->undo[doc->undo_count++] = t;
    doc->undo_bytes += t->bytes;
    trim_undo(doc);
    return 1;
}

static int txn_pure_insert(const yamd_txn *t) {
    size_t i;
    for (i = 0; i < t->count; i++)
        if (t->edits[i].removed_len != 0) return 0;
    return t->count > 0;
}

static int txn_pure_delete(const yamd_txn *t) {
    size_t i;
    for (i = 0; i < t->count; i++)
        if (t->edits[i].inserted_len != 0) return 0;
    return t->count > 0;
}

/* Typing merges only when it continues exactly where the previous transaction
 * ended; backspacing merges only when it continues leftwards. A gap or a
 * different merge key starts a new undo step. */
static int txn_can_merge(const yamd_txn *last, const yamd_txn *t) {
    const yamd_txn_edit *le, *ne;
    if (!last || last->merge_key != t->merge_key || t->merge_key == YAMD_MERGE_NONE) return 0;
    if (t->count != 1 || last->count == 0) return 0;
    if (t->time < last->time || t->time - last->time > YAMD_UNDO_MERGE_SECONDS) return 0;
    le = &last->edits[last->count - 1];
    ne = &t->edits[0];
    if (t->merge_key == YAMD_MERGE_INSERT)
        return txn_pure_insert(last) && ne->removed_len == 0 &&
               ne->start == le->start + le->inserted_len;
    if (t->merge_key == YAMD_MERGE_BACKSPACE)
        return txn_pure_delete(last) && ne->inserted_len == 0 &&
               ne->start + ne->removed_len == le->start;
    return 0;
}

static int txn_absorb(yamd_doc *doc, yamd_txn *last, yamd_txn *t) {
    size_t i;
    if (!txn_reserve(last, last->count + t->count)) return 0;
    for (i = 0; i < t->count; i++) last->edits[last->count++] = t->edits[i];
    last->time = t->time;
    last->caret_after = t->caret_after;
    last->anchor_after = t->anchor_after;
    t->count = 0;            /* the edits moved; do not free their strings */
    txn_free(t);
    doc->undo_bytes -= last->bytes;
    txn_recount(last);
    doc->undo_bytes += last->bytes;
    return 1;
}

void yamd_doc_begin_transaction(yamd_doc *doc) {
    if (doc->txn_open) return;
    doc->open_txn = txn_new(doc, YAMD_MERGE_NONE);
    if (doc->open_txn) doc->txn_open = 1;
}

void yamd_doc_end_transaction(yamd_doc *doc) {
    yamd_txn *t = doc->open_txn;
    doc->open_txn = NULL;
    doc->txn_open = 0;
    if (!t) return;
    if (t->count == 0) {
        txn_free(t);
        return;
    }
    t->caret_after = doc->caret;
    t->anchor_after = doc->anchor;
    if (doc->undo_count > 0 && txn_can_merge(doc->undo[doc->undo_count - 1], t) &&
        txn_absorb(doc, doc->undo[doc->undo_count - 1], t))
        return;
    if (!push_undo(doc, t, 1)) txn_free(t);
}

/* ---- buffer edits ---- */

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

static int is_boundary(const yamd_doc *doc, size_t at) {
    if (at > doc->len) return 0;
    if (at == 0 || at == doc->len) return 1;
    return ((unsigned char)doc->buf[at] & 0xC0) != 0x80;
}

static size_t map_offset(size_t p, size_t start, size_t end, size_t new_len) {
    if (p <= start) return p;
    if (p >= end) return p - (end - start) + new_len;
    return start + new_len;
}

/* Applies one edit without recording it or touching the transaction state.
 * Used by undo and redo, where the selection is restored separately. */
static int apply_raw(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len) {
    size_t tail;
    if (start > end || end > doc->len) return 0;
    if (len && !text) return 0;
    if (!reserve(doc, doc->len - (end - start) + len)) return 0;
    tail = doc->len - end;
    if (tail) memmove(doc->buf + start + len, doc->buf + end, tail);
    if (len) memcpy(doc->buf + start, text, len);
    doc->len = doc->len - (end - start) + len;
    doc->buf[doc->len] = '\0';
    doc->line_valid = 0;
    doc->modified = 1;
    return 1;
}

/* Applies one edit; when a transaction is open, records the inverse in it.
 * `move_caret` is true for typing and deleting, false for a programmatic
 * replacement, where the selection is mapped instead (TC-TXT-008). */
static int replace_range(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len,
                         int move_caret) {
    yamd_txn *t = doc->open_txn;
    yamd_pending_edit pending;
    size_t tail;
    int have_pending = 0;

    if (start > end || end > doc->len) return 0;
    if (!is_boundary(doc, start) || !is_boundary(doc, end)) return 0;
    if (len && !text) return 0;
    if (len && !yamd_utf8_valid(text, len)) return 0;
    if (!reserve(doc, doc->len - (end - start) + len)) return 0;
    if (t) {
        if (!txn_reserve(t, t->count + 1)) return 0;
        if (!pending_prepare(&pending, doc->buf, start, end, text, len)) return 0;
        have_pending = 1;
    }

    tail = doc->len - end;
    if (tail) memmove(doc->buf + start + len, doc->buf + end, tail);
    if (len) memcpy(doc->buf + start, text, len);
    doc->len = doc->len - (end - start) + len;
    doc->buf[doc->len] = '\0';
    if (have_pending) pending_append(t, &pending);
    doc->line_valid = 0;
    doc->modified = 1;

    if (move_caret) {
        doc->caret = doc->anchor = start + len;
    } else {
        doc->caret = map_offset(doc->caret, start, end, len);
        doc->anchor = map_offset(doc->anchor, start, end, len);
    }
    return 1;
}

/* ---- public editing API ---- */

void yamd_doc_init(yamd_doc *doc) {
    memset(doc, 0, sizeof *doc);
    doc->eol = YAMD_EOL_LF;
    doc->undo_limit_steps = 2000;
    doc->undo_limit_bytes = 32u * 1024u * 1024u;
}

static void clear_history(yamd_doc *doc) {
    size_t i;
    for (i = 0; i < doc->undo_count; i++) txn_free(doc->undo[i]);
    doc->undo_count = 0;
    doc->undo_bytes = 0;
    clear_redo(doc);
    if (doc->open_txn) txn_free(doc->open_txn);
    doc->open_txn = NULL;
    doc->txn_open = 0;
}

void yamd_doc_free(yamd_doc *doc) {
    clear_history(doc);
    free(doc->undo);
    free(doc->redo);
    free(doc->line_starts);
    free(doc->buf);
    free(doc->path);
    memset(doc, 0, sizeof *doc);
}

int yamd_doc_set_text(yamd_doc *doc, const char *text, size_t len) {
    if (!text && len) return 0;
    if (!yamd_utf8_valid(text, len)) return 0;
    if (!reserve(doc, len)) return 0;
    if (len) memcpy(doc->buf, text, len);
    doc->buf[len] = '\0';
    doc->len = len;
    doc->caret = 0;
    doc->anchor = 0;
    doc->modified = 0;
    doc->line_valid = 0;
    clear_history(doc);
    return 1;
}

int yamd_doc_insert(yamd_doc *doc, const char *text, size_t len) {
    size_t start = doc->caret, end = doc->anchor;
    int implicit = !doc->txn_open;
    int ok;

    if (!text && len) return 0;
    if (!yamd_utf8_valid(text, len)) return 0;
    if (start > end) {
        size_t t = start;
        start = end;
        end = t;
    }
    if (implicit) {
        doc->open_txn = txn_new(doc, YAMD_MERGE_INSERT);
        if (!doc->open_txn) return 0;
        doc->txn_open = 1;
    }
    ok = replace_range(doc, start, end, text, len, 1);
    if (implicit) yamd_doc_end_transaction(doc);
    return ok;
}

int yamd_doc_backspace(yamd_doc *doc) {
    size_t start = doc->caret, end = doc->anchor;
    int implicit = !doc->txn_open;
    int ok;

    if (start > end) {
        size_t t = start;
        start = end;
        end = t;
    }
    if (start == end) {
        int n;
        if (doc->caret == 0) return 0;
        n = yamd_utf8_prev(doc->buf, doc->len, doc->caret);
        start = doc->caret - (size_t)n;
        end = doc->caret;
    }
    if (implicit) {
        doc->open_txn = txn_new(doc, YAMD_MERGE_BACKSPACE);
        if (!doc->open_txn) return 0;
        doc->txn_open = 1;
    }
    ok = replace_range(doc, start, end, NULL, 0, 1);
    if (implicit) yamd_doc_end_transaction(doc);
    return ok;
}

int yamd_doc_replace(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len) {
    int implicit = !doc->txn_open;
    int ok;

    if (start > end || end > doc->len) return 0;
    if (!is_boundary(doc, start) || !is_boundary(doc, end)) return 0;
    if (!text && len) return 0;
    if (len && !yamd_utf8_valid(text, len)) return 0;
    if (start == end && len == 0) return 1;
    if (implicit) {
        doc->open_txn = txn_new(doc, YAMD_MERGE_NONE);
        if (!doc->open_txn) return 0;
        doc->txn_open = 1;
    }
    ok = replace_range(doc, start, end, text, len, 0);
    if (implicit) yamd_doc_end_transaction(doc);
    return ok;
}

int yamd_doc_undo(yamd_doc *doc) {
    yamd_txn *t;
    size_t i;

    if (doc->txn_open || doc->undo_count == 0) return 0;
    t = doc->undo[--doc->undo_count];
    doc->undo_bytes -= t->bytes;
    for (i = t->count; i > 0; i--) {
        const yamd_txn_edit *e = &t->edits[i - 1];
        if (!apply_raw(doc, e->start, e->start + e->inserted_len, e->removed, e->removed_len)) {
            txn_free(t);
            return 0;
        }
    }
    if (!reserve_txns(&doc->redo, &doc->redo_cap, doc->redo_count + 1)) {
        txn_free(t);
        return 0;
    }
    doc->redo[doc->redo_count++] = t;
    doc->caret = t->caret_before;
    doc->anchor = t->anchor_before;
    doc->modified = 1;
    return 1;
}

int yamd_doc_redo(yamd_doc *doc) {
    yamd_txn *t;
    size_t i;

    if (doc->txn_open || doc->redo_count == 0) return 0;
    t = doc->redo[--doc->redo_count];
    for (i = 0; i < t->count; i++) {
        const yamd_txn_edit *e = &t->edits[i];
        if (!apply_raw(doc, e->start, e->start + e->removed_len, e->inserted, e->inserted_len)) {
            txn_free(t);
            return 0;
        }
    }
    doc->caret = t->caret_after;
    doc->anchor = t->anchor_after;
    if (!push_undo(doc, t, 0)) txn_free(t);
    return 1;
}

int yamd_doc_can_undo(const yamd_doc *doc) { return doc->undo_count > 0; }
int yamd_doc_can_redo(const yamd_doc *doc) { return doc->redo_count > 0; }

void yamd_doc_set_undo_limit(yamd_doc *doc, size_t steps, size_t bytes) {
    doc->undo_limit_steps = steps;
    doc->undo_limit_bytes = bytes;
    trim_undo(doc);
}

/* ---- navigation ---- */

void yamd_doc_left(yamd_doc *doc) {
    if (yamd_doc_has_selection(doc)) {
        size_t start = doc->caret < doc->anchor ? doc->caret : doc->anchor;
        doc->caret = doc->anchor = start;
        return;
    }
    if (doc->caret == 0) return;
    {
        int n = yamd_utf8_prev(doc->buf, doc->len, doc->caret);
        doc->caret -= (size_t)n;
        doc->anchor = doc->caret;
    }
}

void yamd_doc_to_end(yamd_doc *doc) {
    doc->caret = doc->len;
    doc->anchor = doc->len;
}

int yamd_doc_has_selection(const yamd_doc *doc) { return doc->caret != doc->anchor; }

/* ---- line index ---- */

static int grow_starts(yamd_doc *doc, size_t need) {
    size_t cap;
    size_t *starts;
    if (need <= doc->line_cap) return 1;
    cap = doc->line_cap ? doc->line_cap : 32;
    while (cap < need) cap *= 2;
    starts = (size_t *)realloc(doc->line_starts, cap * sizeof *starts);
    if (!starts) return 0;
    doc->line_starts = starts;
    doc->line_cap = cap;
    return 1;
}

static int line_index_build(yamd_doc *doc) {
    size_t starts_cap = 32;
    size_t *starts = (size_t *)malloc(starts_cap * sizeof *starts);
    size_t count = 0, i = 0;

    if (!starts) return 0;
    starts[count++] = 0;
    while (i < doc->len) {
        size_t br = 0;
        if (doc->buf[i] == '\r')
            br = (i + 1 < doc->len && doc->buf[i + 1] == '\n') ? 2 : 1;
        else if (doc->buf[i] == '\n')
            br = 1;
        if (br) {
            i += br;
            if (i < doc->len) {
                if (count == starts_cap) {
                    size_t cap = starts_cap * 2;
                    size_t *grown = (size_t *)realloc(starts, cap * sizeof *starts);
                    if (!grown) {
                        free(starts);
                        return 0;
                    }
                    starts = grown;
                    starts_cap = cap;
                }
                starts[count++] = i;
            }
        } else {
            i++;
        }
    }
    free(doc->line_starts);
    doc->line_starts = starts;
    doc->line_count = count;
    doc->line_cap = starts_cap;
    doc->line_valid = 1;
    return 1;
}

/* The index is a cache: building it does not change the document, so a const
 * view may fill it in. */
static int line_index_ensure(const yamd_doc *doc) {
    yamd_doc *mutable_doc = (yamd_doc *)doc;
    if (mutable_doc->line_valid) return 1;
    return line_index_build(mutable_doc);
}

int yamd_doc_line_count(const yamd_doc *doc) {
    if (!line_index_ensure(doc)) return 0;
    return (int)doc->line_count;
}

size_t yamd_doc_line_start(const yamd_doc *doc, int line) {
    if (!line_index_ensure(doc) || line < 1 || (size_t)line > doc->line_count) return doc->len;
    return doc->line_starts[line - 1];
}

void yamd_doc_line_col(const yamd_doc *doc, size_t offset, int *line, int *col) {
    size_t lo = 0, hi, start;
    const char *base;
    if (offset > doc->len) offset = doc->len;
    if (!line_index_ensure(doc) || doc->line_count == 0) {
        if (line) *line = 1;
        if (col) *col = 1;
        return;
    }
    hi = doc->line_count - 1;
    while (lo < hi) {
        size_t mid = lo + (hi - lo + 1) / 2;
        if (doc->line_starts[mid] <= offset) lo = mid;
        else hi = mid - 1;
    }
    start = doc->line_starts[lo];
    if (line) *line = (int)lo + 1;
    base = doc->buf ? doc->buf : "";
    if (col) *col = (int)yamd_utf8_count(base + start, offset - start) + 1;
}

/* ---- path ---- */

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
