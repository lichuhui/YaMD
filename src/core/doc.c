#include "core/doc.h"
#include "core/grapheme.h"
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
#define YAMD_MERGE_DELETE 3
/* Multi-cursor typing burst laid down by yamd_doc_replace_many (plan D4). The
 * value is appended so the single-cursor keys keep their numbers. */
#define YAMD_MERGE_MULTI_INPUT 4

#define YAMD_PIECE_BLOCK 128

/* Test seam: the allocation after `n` successful ones fails once, then the
 * counter disables itself. -1 keeps the normal allocator. Tests use this to
 * reach the out-of-memory cleanup paths; the product never calls it. */
static int g_alloc_fail_after = -1;

void yamd_doc_test_fail_alloc_after(int n) { g_alloc_fail_after = n; }

static int test_alloc_fails(void) {
    if (g_alloc_fail_after < 0) return 0;
    if (g_alloc_fail_after == 0) {
        g_alloc_fail_after = -1;
        return 1;
    }
    g_alloc_fail_after--;
    return 0;
}

static void *doc_malloc(size_t n) { return test_alloc_fails() ? NULL : malloc(n); }
static void *doc_calloc(size_t n, size_t size) {
    return test_alloc_fails() ? NULL : calloc(n, size);
}
static void *doc_realloc(void *ptr, size_t n) {
    return test_alloc_fails() ? NULL : realloc(ptr, n);
}

#define malloc(n) doc_malloc(n)
#define calloc(n, size) doc_calloc(n, size)
#define realloc(ptr, n) doc_realloc(ptr, n)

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
    /* Multi-cursor snapshots (FR-WYS-024, plan D3). Only allocated when the
     * cursor set had more than one element at that point; single-cursor
     * transactions restore through caret_before/after and allocate nothing
     * extra, which keeps the single-cursor allocation-failure paths unchanged
     * (TC-TXT-M1-OOM). before_cursors/after_cursors are always non-NULL with
     * a count of N > 1 when present. */
    yamd_caret_range *before_cursors;
    size_t before_cursor_count;
    yamd_caret_range *after_cursors;
    size_t after_cursor_count;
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

/* ---- piece table (treap) ---- */

struct yamd_piece {
    unsigned char source;  /* 0 = original, 1 = added */
    size_t start;
    size_t len;
    size_t bytes;          /* bytes in this subtree */
    uint32_t prio;
    struct yamd_piece *left, *right;
};

static uint32_t g_piece_prio = 0x9E3779B9u;

static uint32_t next_prio(void) {
    uint32_t x = g_piece_prio;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_piece_prio = x;
    return x;
}

static const char *piece_data(const yamd_doc *doc, const struct yamd_piece *p) {
    return p->source ? doc->added + p->start : doc->original + p->start;
}

static size_t node_bytes(const struct yamd_piece *n) {
    return n ? n->bytes : 0;
}

static void node_update(struct yamd_piece *n) {
    if (n) n->bytes = node_bytes(n->left) + n->len + node_bytes(n->right);
}

static struct yamd_piece *node_new(unsigned char source, size_t start, size_t len) {
    struct yamd_piece *n = (struct yamd_piece *)malloc(sizeof *n);
    if (!n) return NULL;
    n->source = source;
    n->start = start;
    n->len = len;
    n->bytes = len;
    n->prio = next_prio();
    n->left = n->right = NULL;
    return n;
}

static void tree_free(struct yamd_piece *n) {
    if (!n) return;
    tree_free(n->left);
    tree_free(n->right);
    free(n);
}

static struct yamd_piece *merge(struct yamd_piece *a, struct yamd_piece *b) {
    if (!a) return b;
    if (!b) return a;
    if (a->prio > b->prio) {
        a->right = merge(a->right, b);
        node_update(a);
        return a;
    }
    b->left = merge(a, b->left);
    node_update(b);
    return b;
}

/* Splits the tree at a byte offset. `spare` holds one preallocated node for
 * the case where the offset falls inside a piece; it is set to NULL when
 * consumed, so the caller can free it when it was not needed. */
static int split_tree(struct yamd_piece *root, size_t offset,
                      struct yamd_piece **a, struct yamd_piece **b,
                      struct yamd_piece **spare) {
    size_t left;
    if (!root) {
        *a = NULL;
        *b = NULL;
        return 1;
    }
    left = node_bytes(root->left);
    if (offset < left) {
        if (!split_tree(root->left, offset, a, &root->left, spare)) return 0;
        node_update(root);
        *b = root;
        return 1;
    }
    if (offset > left + root->len) {
        if (!split_tree(root->right, offset - left - root->len, &root->right, b, spare)) return 0;
        node_update(root);
        *a = root;
        return 1;
    }
    if (offset == left) {
        *a = root->left;
        root->left = NULL;
        node_update(root);
        *b = root;
        return 1;
    }
    if (offset == left + root->len) {
        *b = root->right;
        root->right = NULL;
        node_update(root);
        *a = root;
        return 1;
    }
    {
        struct yamd_piece *half, *right;
        size_t within = offset - left;
        if (!*spare) return 0;
        half = *spare;
        *spare = NULL;
        right = root->right;
        half->source = root->source;
        half->start = root->start + within;
        half->len = root->len - within;
        half->bytes = half->len;
        half->prio = next_prio();
        half->left = NULL;
        half->right = NULL;
        root->len = within;
        root->right = NULL;
        node_update(root);
        *a = root;
        *b = merge(half, right);
        return 1;
    }
}

static int added_reserve(yamd_doc *doc, size_t need) {
    size_t cap;
    char *added;
    if (need <= doc->added_cap) return 1;
    cap = doc->added_cap ? doc->added_cap : 256;
    while (cap < need) cap *= 2;
    added = (char *)realloc(doc->added, cap);
    if (!added) return 0;
    doc->added = added;
    doc->added_cap = cap;
    return 1;
}

static int cache_reserve(yamd_doc *doc, size_t need) {
    size_t cap;
    char *buf;
    if (need <= doc->cap) return 1;
    cap = doc->cap ? doc->cap : 64;
    while (cap < need) cap *= 2;
    buf = (char *)realloc(doc->buf, cap);
    if (!buf) return 0;
    doc->buf = buf;
    doc->cap = cap;
    return 1;
}

static void materialize_node(const yamd_doc *doc, const struct yamd_piece *n, char **out) {
    if (!n) return;
    materialize_node(doc, n->left, out);
    if (n->len) {
        memcpy(*out, piece_data(doc, n), n->len);
        *out += n->len;
    }
    materialize_node(doc, n->right, out);
}

static int materialize(yamd_doc *doc) {
    char *out;
    if (!cache_reserve(doc, doc->len + 1)) return 0;
    out = doc->buf;
    materialize_node(doc, doc->pieces, &out);
    doc->buf[doc->len] = '\0';
    doc->materialized = 1;
    return 1;
}

const char *yamd_doc_text(const yamd_doc *doc) {
    yamd_doc *mutable_doc = (yamd_doc *)doc;   /* the cache is not content */
    const struct yamd_piece *root = mutable_doc->pieces;
    /* One piece covering the original text and nothing appended: the text *is*
     * that buffer. This is what a freshly opened document looks like, and
     * skipping the copy here is a 10 MB memcpy the open does not make
     * (TC-LAY-014). The terminator is checked, not assumed - the shortcut is
     * only taken where the string really ends where the text does. */
    if (!mutable_doc->materialized && root && !root->left && !root->right && !root->source &&
        root->start == 0 && root->len == doc->len &&
        mutable_doc->original && mutable_doc->original_cap > doc->len &&
        mutable_doc->original[doc->len] == '\0') {
        return mutable_doc->original;
    }
    if (!mutable_doc->materialized && !materialize(mutable_doc))
        return mutable_doc->buf ? mutable_doc->buf : "";
    return mutable_doc->buf ? mutable_doc->buf : "";
}

static void copy_node_range(const yamd_doc *doc, const struct yamd_piece *n, size_t base,
                            size_t start, size_t end, char *out, size_t *out_at) {
    size_t left, node_start, from, to;
    if (!n) return;
    left = node_bytes(n->left);
    node_start = base + left;
    if (start < node_start)
        copy_node_range(doc, n->left, base, start, end, out, out_at);
    from = start > node_start ? start : node_start;
    to = end < node_start + n->len ? end : node_start + n->len;
    if (to > from) {
        memcpy(out + *out_at, piece_data(doc, n) + (from - node_start), to - from);
        *out_at += to - from;
    }
    if (end > node_start + n->len)
        copy_node_range(doc, n->right, node_start + n->len, start, end, out, out_at);
}

static void copy_range(const yamd_doc *doc, size_t start, size_t end, char *out) {
    size_t out_at = 0;
    copy_node_range(doc, doc->pieces, 0, start, end, out, &out_at);
}

/* Replaces [start,end) using pieces the caller already allocated: `spare1` and
 * `spare2` are the two split spares, `ins` the node for the inserted bytes
 * (NULL when len == 0). The doc->added store must already have room for `len`
 * more bytes at doc->added_len. Nothing here allocates, so the edit itself
 * cannot fail - the batch path (yamd_doc_replace_many) relies on that to keep
 * a multi-range replacement atomic. Consumes all three nodes: a split spare
 * becomes a tree node when the split lands inside a piece and is freed when it
 * does not; `ins` joins the tree. */
static void pieces_replace_prepared(yamd_doc *doc, size_t start, size_t end, const char *text,
                                    size_t len, struct yamd_piece *spare1,
                                    struct yamd_piece *spare2, struct yamd_piece *ins) {
    struct yamd_piece *a, *b, *mid, *c;
    size_t added_start = doc->added_len;

    if (len) {
        ins->source = 1;
        ins->start = added_start;
        ins->len = len;
        ins->bytes = len;
        ins->prio = next_prio();
        ins->left = ins->right = NULL;
        memcpy(doc->added + added_start, text, len);
    }
    if (!split_tree(doc->pieces, start, &a, &b, &spare1) ||
        !split_tree(b, end - start, &mid, &c, &spare2)) {
        /* Unreachable: a non-NULL spare makes split_tree allocation-free. */
        free(spare1);
        free(spare2);
        free(ins);
        return;
    }
    tree_free(mid);
    if (len) {
        doc->added_len += len;
        doc->pieces = merge(a, merge(ins, c));
    } else {
        doc->pieces = merge(a, c);
    }
    free(spare1);
    free(spare2);
    doc->len = doc->len - (end - start) + len;
    doc->materialized = 0;
}

/* Replaces [start,end): split, drop the middle pieces, insert one piece for
 * the new bytes. Two spare nodes make a split inside a piece allocation-free
 * after this function has checked for OOM. */
static int pieces_replace(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len) {
    struct yamd_piece *spare1 = node_new(0, 0, 0);
    struct yamd_piece *spare2 = node_new(0, 0, 0);
    struct yamd_piece *ins = NULL;
    size_t added_start = doc->added_len;

    if (!spare1 || !spare2) {
        free(spare1);
        free(spare2);
        return 0;
    }
    if (len) {
        ins = node_new(0, 0, 0);
        if (!ins) {
            free(spare1);
            free(spare2);
            return 0;
        }
    }
    if (!added_reserve(doc, added_start + len)) {
        free(spare1);
        free(spare2);
        free(ins);
        return 0;
    }
    pieces_replace_prepared(doc, start, end, text, len, spare1, spare2, ins);
    return 1;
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
    free(t->before_cursors);
    free(t->after_cursors);
    free(t);
}

/* Copies the cursor set for an undo snapshot, or returns NULL with *out_n = 0
 * when there is nothing extra to store: a single-cursor transaction restores
 * through caret_before/after, so only a set with more than one element is
 * copied (and then items[0] mirrors doc->caret/anchor exactly as at commit). */
static yamd_caret_range *snapshot_cursors(const yamd_doc *doc, size_t *out_n) {
    size_t n = doc->cursors.count;
    yamd_caret_range *arr;
    *out_n = 0;
    if (n <= 1 || !doc->cursors.items) return NULL;
    if (n > YAMD_MULTI_CARET_MAX) n = YAMD_MULTI_CARET_MAX;
    arr = (yamd_caret_range *)malloc(n * sizeof *arr);
    if (!arr) return NULL;
    memcpy(arr, doc->cursors.items, n * sizeof *arr);
    arr[0].caret = doc->caret;
    arr[0].anchor = doc->anchor;
    *out_n = n;
    return arr;
}

static yamd_txn *txn_new(const yamd_doc *doc, int merge_key) {
    yamd_txn *t = (yamd_txn *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->caret_before = doc->caret;
    t->anchor_before = doc->anchor;
    t->time = yamd_clock_now();
    t->merge_key = merge_key;
    t->bytes = sizeof *t;
    t->before_cursors = snapshot_cursors(doc, &t->before_cursor_count);
    if (t->before_cursors) t->bytes += t->before_cursor_count * sizeof *t->before_cursors;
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
    if (t->before_cursors) bytes += t->before_cursor_count * sizeof *t->before_cursors;
    if (t->after_cursors) bytes += t->after_cursor_count * sizeof *t->after_cursors;
    t->bytes = bytes;
}

static int pending_prepare(yamd_pending_edit *p, const yamd_doc *doc, size_t start, size_t end,
                           const char *text, size_t len) {
    memset(p, 0, sizeof *p);
    p->start = start;
    p->removed_len = end - start;
    p->inserted_len = len;
    if (p->removed_len) {
        p->removed = (char *)malloc(p->removed_len);
        if (!p->removed) return 0;
        copy_range(doc, start, end, p->removed);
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

static void pending_free(yamd_pending_edit *p) {
    free(p->removed);
    free(p->inserted);
    p->removed = NULL;
    p->inserted = NULL;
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

/* Multi-cursor typing merge (FR-WYS-024, plan D4): a burst of pure insertions
 * over N > 1 cursors absorbs the next burst when every slot continues right
 * after the text the previous burst inserted there. Both transactions store
 * their edits right-to-left by original position, so the last N edits of
 * `last` line up slot-for-slot with the N edits of `t`. */
static int txn_can_merge_multi(const yamd_txn *last, const yamd_txn *t) {
    size_t n, k;
    if (t->time < last->time || t->time - last->time > YAMD_UNDO_MERGE_SECONDS) return 0;
    if (!last->after_cursors || last->after_cursor_count < 2) return 0;
    n = last->after_cursor_count;
    if (!t->after_cursors || t->after_cursor_count != n) return 0;
    if (t->count != n || last->count < n || last->count % n != 0) return 0;
    if (!txn_pure_insert(last) || !txn_pure_insert(t)) return 0;
    /* Edits are stored right-to-left by position, so index 0 is the rightmost
     * slot and higher indices are slots further left. A slot's position in the
     * buffer after `last` is where `last` left it: the stored start, plus the
     * bytes it inserted, plus every insertion of the slots to its left (those
     * shift it right). `t`'s starts are already in that post-`last` buffer. */
    {
        size_t left_shift = 0;
        for (k = n; k-- > 0;) {
            const yamd_txn_edit *le = &last->edits[last->count - n + k];
            const yamd_txn_edit *ne = &t->edits[k];
            if (ne->removed_len != 0) return 0;
            if (ne->start != le->start + le->inserted_len + left_shift) return 0;
            left_shift += le->inserted_len;
        }
    }
    return 1;
}
static int txn_can_merge(const yamd_txn *last, const yamd_txn *t) {
    const yamd_txn_edit *le, *ne;
    if (!last || last->merge_key != t->merge_key || t->merge_key == YAMD_MERGE_NONE) return 0;
    if (t->merge_key == YAMD_MERGE_MULTI_INPUT) return txn_can_merge_multi(last, t);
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
    if (t->merge_key == YAMD_MERGE_DELETE)
        return txn_pure_delete(last) && ne->inserted_len == 0 && ne->start == le->start;
    return 0;
}

static int txn_absorb(yamd_doc *doc, yamd_txn *last, yamd_txn *t) {
    size_t i;
    if (!txn_reserve(last, last->count + t->count)) return 0;
    for (i = 0; i < t->count; i++) last->edits[last->count++] = t->edits[i];
    last->time = t->time;
    last->caret_after = t->caret_after;
    last->anchor_after = t->anchor_after;
    if (t->after_cursors) {
        free(last->after_cursors);
        last->after_cursors = t->after_cursors;
        last->after_cursor_count = t->after_cursor_count;
        t->after_cursors = NULL;
        t->after_cursor_count = 0;
    }
    t->count = 0;            /* the edits moved; do not free their strings */
    txn_free(t);
    doc->undo_bytes -= last->bytes;
    txn_recount(last);
    doc->undo_bytes += last->bytes;
    return 1;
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
    t->after_cursors = snapshot_cursors(doc, &t->after_cursor_count);
    if (t->after_cursors) t->bytes += t->after_cursor_count * sizeof *t->after_cursors;
    if (doc->undo_count > 0 && txn_can_merge(doc->undo[doc->undo_count - 1], t) &&
        txn_absorb(doc, doc->undo[doc->undo_count - 1], t))
        return;
    if (!push_undo(doc, t, 1)) txn_free(t);
}

/* ---- buffer edits ---- */

static int byte_at(const yamd_doc *doc, size_t at, unsigned char *out) {
    if (at >= doc->len) return 0;
    copy_range(doc, at, at + 1, (char *)out);
    return 1;
}

static int is_boundary(const yamd_doc *doc, size_t at) {
    unsigned char c = 0;
    if (at > doc->len) return 0;
    if (at == 0 || at == doc->len) return 1;
    if (!byte_at(doc, at, &c)) return 0;
    return (c & 0xC0) != 0x80;
}

static size_t map_offset(size_t p, size_t start, size_t end, size_t new_len) {
    if (p <= start) return p;
    if (p >= end) return p - (end - start) + new_len;
    return start + new_len;
}

/* Patches the materialized copy and the line index for one replacement that
 * just went through pieces_replace. Keeping both incremental is what makes a
 * single key on the 10 MB document cost microseconds instead of a full
 * memcpy/scan: the materialized buffer is the document's cached view that the
 * rendered view's incremental parse and the line index both read. A cache that
 * cannot be patched (never materialized, allocation failed, or the inserted
 * bytes point into the buffer being moved) is simply left invalid for the next
 * reader to rebuild. */
static void patch_line_index(yamd_doc *doc, size_t start, size_t end, size_t old_len,
                             size_t new_len);

static int doc_after_replace(yamd_doc *doc, size_t start, size_t end, const char *text,
                             size_t len, int was_materialized, size_t old_len) {
    size_t new_len = old_len - (end - start) + len;
    const char *insert = text;
    char *owned = NULL;
    int line_was_valid = doc->line_valid;

    if (was_materialized && doc->buf) {
        if (!cache_reserve(doc, new_len + 1)) {
            doc->materialized = 0;
        } else {
            if (len && text && text >= doc->buf && text < doc->buf + old_len + 1) {
                owned = (char *)malloc(len);
                if (!owned) {
                    doc->materialized = 0;
                    return 0;
                }
                memcpy(owned, text, len);
                insert = owned;
            }
            memmove(doc->buf + start + len, doc->buf + end, old_len - end + 1);
            if (len) memcpy(doc->buf + start, insert, len);
            free(owned);
            doc->materialized = 1;
        }
    } else {
        doc->materialized = 0;
    }
    if (line_was_valid && doc->materialized && doc->line_starts) {
        patch_line_index(doc, start, end, old_len, new_len);
    } else {
        doc->line_valid = 0;
    }
    return 1;
}

/* Incremental line index update for `doc->buf`: keeps the rows before the
 * edited line, re-scans from that line to the first untouched row after the
 * edit (the edited bytes are usually a few characters), shifts the untouched
 * tail by the edit's byte delta and moves it once. */
static void patch_line_index(yamd_doc *doc, size_t start, size_t end, size_t old_len,
                             size_t new_len) {
    size_t *starts = doc->line_starts;
    size_t old_count = doc->line_count;
    size_t i0, suffix_idx, prefix_count, mid_cap = 64, mid_count = 0;
    size_t *mid;
    ptrdiff_t delta = (ptrdiff_t)new_len - (ptrdiff_t)old_len;
    size_t region_start, limit, pos;
    const char *base = doc->buf;
    size_t total;

    if (!starts || old_count == 0) {
        doc->line_valid = 0;
        return;
    }
    /* Last line starting at or before the edit: it is the first row whose text
     * may change. */
    {
        size_t lo = 0, hi = old_count - 1;
        while (lo < hi) {
            size_t m = lo + (hi - lo + 1) / 2;
            if (starts[m] <= start) lo = m;
            else hi = m - 1;
        }
        i0 = lo;
    }
    prefix_count = i0 + 1;
    /* First old row strictly past the edit end: its shift is the only thing
     * that changes about the untouched suffix. A row starting exactly at
     * `end` may have lost the break before it, so it is re-scanned. */
    {
        size_t lo = 0, hi = old_count;
        while (lo < hi) {
            size_t m = lo + (hi - lo) / 2;
            if (starts[m] <= end) lo = m + 1;
            else hi = m;
        }
        suffix_idx = lo;
    }
    region_start = starts[i0];
    if (suffix_idx < old_count) {
        ptrdiff_t lim = (ptrdiff_t)starts[suffix_idx] + delta;
        if (lim < 0) {
            doc->line_valid = 0;
            return;
        }
        limit = (size_t)lim;
    } else {
        limit = new_len;
    }
    if (limit < region_start || limit > new_len) {
        doc->line_valid = 0;
        return;
    }
    mid = (size_t *)malloc(mid_cap * sizeof *mid);
    if (!mid) {
        doc->line_valid = 0;
        return;
    }
    for (pos = region_start; pos < limit && pos < new_len;) {
        size_t next = pos + 1;
        int is_break = 0;
        if (base[pos] == '\r') {
            is_break = 1;
            next = pos + ((pos + 1 < new_len && base[pos + 1] == '\n') ? 2 : 1);
        } else if (base[pos] == '\n') {
            is_break = 1;
            next = pos + 1;
        }
        if (is_break && next < limit) {
            if (mid_count == mid_cap) {
                size_t cap = mid_cap * 2;
                size_t *grown = (size_t *)realloc(mid, cap * sizeof *mid);
                if (!grown) {
                    free(mid);
                    doc->line_valid = 0;
                    return;
                }
                mid = grown;
                mid_cap = cap;
            }
            mid[mid_count++] = next;
        }
        pos = next;
    }
    total = prefix_count + mid_count + (old_count - suffix_idx);
    if (total > doc->line_cap) {
        size_t cap = doc->line_cap ? doc->line_cap : 32;
        size_t *grown;
        while (cap < total) cap *= 2;
        grown = (size_t *)realloc(doc->line_starts, cap * sizeof *grown);
        if (!grown) {
            free(mid);
            doc->line_valid = 0;
            return;
        }
        starts = doc->line_starts = grown;
        doc->line_cap = cap;
    }
    /* Move the untouched suffix, adjusting every offset by the edit delta.
     * The suffix can shift left when the edit removed line breaks and right
     * when it added them; the two directions need opposite loop orders or the
     * copy overwrites a source slot before reading it. */
    {
        size_t suffix_count = old_count - suffix_idx;
        size_t dst = prefix_count + mid_count;
        if (dst < suffix_idx) {
            size_t j;
            for (j = 0; j < suffix_count; j++)
                starts[dst + j] = (size_t)((ptrdiff_t)starts[suffix_idx + j] + delta);
        } else {
            size_t j = suffix_count;
            while (j > 0) {
                j--;
                starts[dst + j] = (size_t)((ptrdiff_t)starts[suffix_idx + j] + delta);
            }
        }
    }
    if (mid_count) memcpy(starts + prefix_count, mid, mid_count * sizeof *mid);
    doc->line_count = total;
    doc->line_valid = 1;
    free(mid);
}

/* Before the first edit of a freshly opened document there is no cached buffer:
 * yamd_doc_text's single-piece shortcut hands back `original` directly. Seed
 * the cache from it once (one 10 MB memcpy on the first keystroke) so this and
 * every later edit can patch the buffer in place instead of rebuilding it from
 * the piece tree each frame. */
static void seed_materialized(yamd_doc *doc) {
    if (doc->materialized || doc->buf || !doc->original || doc->original_len != doc->len)
        return;
    if (!cache_reserve(doc, doc->len + 1)) return;
    memcpy(doc->buf, doc->original, doc->len + 1);
    doc->materialized = 1;
}

/* The change record every buffer edit leaves for views and caches: the single
 * dirty range [start, end) -> [start, start + len) and the bumped counters. */
static void doc_record_edit(yamd_doc *doc, size_t start, size_t end, size_t len) {
    doc->edit_serial++;
    doc->edit_incremental = 1;
    doc->edit_start = start;
    doc->edit_end_old = end;
    doc->edit_new_end = start + len;
    doc->modified = 1;
    doc->revision++;
}

static int apply_raw(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len) {
    int was_materialized;
    size_t old_len = doc->len;
    if (start > end || end > doc->len) return 0;
    if (len && !text) return 0;
    seed_materialized(doc);
    was_materialized = doc->materialized;
    if (!pieces_replace(doc, start, end, text, len)) return 0;
    (void)doc_after_replace(doc, start, end, text, len, was_materialized, old_len);
    doc_record_edit(doc, start, end, len);
    return 1;
}

static int replace_range(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len,
                         int move_caret) {
    yamd_txn *t = doc->open_txn;
    yamd_pending_edit pending;
    int have_pending = 0;
    int was_materialized;
    size_t old_len = doc->len;

    if (start > end || end > doc->len) return 0;
    if (!is_boundary(doc, start) || !is_boundary(doc, end)) return 0;
    if (len && !text) return 0;
    if (len && !yamd_utf8_valid(text, len)) return 0;
    seed_materialized(doc);
    was_materialized = doc->materialized;
    if (t) {
        if (!txn_reserve(t, t->count + 1)) return 0;
        if (!pending_prepare(&pending, doc, start, end, text, len)) return 0;
        have_pending = 1;
    }
    if (!pieces_replace(doc, start, end, text, len)) {
        if (have_pending) pending_free(&pending);
        return 0;
    }
    if (have_pending) pending_append(t, &pending);
    (void)doc_after_replace(doc, start, end, text, len, was_materialized, old_len);
    doc_record_edit(doc, start, end, len);

    if (move_caret) {
        doc->caret = doc->anchor = start + len;
    } else {
        doc->caret = map_offset(doc->caret, start, end, len);
        doc->anchor = map_offset(doc->anchor, start, end, len);
    }
    return 1;
}

/* ---- public editing API ---- */

/* Keeps `cursors` at the single primary cursor (FR-WYS-024): every legacy
 * single-cursor entry point funnels here, so a stale multi-cursor set can
 * never survive a plain edit or navigation call. Reuses the owned storage, so
 * it never fails once the set has an element. */
static void doc_cursors_collapse(yamd_doc *doc) {
    if (doc->cursors.count >= 1 && doc->cursors.items) {
        doc->cursors.items[0].anchor = doc->anchor;
        doc->cursors.items[0].caret = doc->caret;
        doc->cursors.count = 1;
        return;
    }
    (void)yamd_caret_set_clear_to_single(&doc->cursors, doc->anchor, doc->caret);
}

void yamd_doc_init(yamd_doc *doc) {
    memset(doc, 0, sizeof *doc);
    doc->eol = YAMD_EOL_LF;
    doc->encoding = YAMD_ENC_UTF8;
    doc->undo_limit_steps = 2000;
    doc->undo_limit_bytes = 32u * 1024u * 1024u;
    doc->remote_images_mode = -1;
    yamd_caret_set_init(&doc->cursors);
    (void)yamd_caret_set_clear_to_single(&doc->cursors, 0, 0);
}

void yamd_doc_free(yamd_doc *doc) {
    clear_history(doc);
    yamd_caret_set_free(&doc->cursors);
    free(doc->undo);
    free(doc->redo);
    free(doc->line_starts);
    free(doc->buf);
    free(doc->original);
    free(doc->added);
    tree_free(doc->pieces);
    free(doc->path);
    memset(doc, 0, sizeof *doc);
}

static int doc_replace_text(yamd_doc *doc, const char *text, size_t len) {
    char *original;
    size_t cap;
    size_t old_len = doc->len;

    /* One byte past the text for the terminator: `yamd_doc_text` hands the
     * document's own buffer out when nothing has been edited, and that shortcut
     * needs the string to end where the text does (TC-LAY-014). */
    if (len + 1 > doc->original_cap) {
        cap = doc->original_cap ? doc->original_cap : 64;
        while (cap < len + 1) cap *= 2;
        original = (char *)realloc(doc->original, cap);
        if (!original) return 0;
        doc->original = original;
        doc->original_cap = cap;
    }
    {
        struct yamd_piece *root = node_new(0, 0, len);
        if (!root) return 0;
        if (len) memcpy(doc->original, text, len);
        doc->original[len] = '\0';
        doc->original_len = len;
        doc->added_len = 0;
        tree_free(doc->pieces);
        doc->pieces = root;
    }
    doc->len = len;
    doc->caret = 0;
    doc->anchor = 0;
    doc_cursors_collapse(doc);
    doc->modified = 0;
    doc->materialized = 0;
    doc->line_valid = 0;
    clear_history(doc);
    /* New content is a change like any other: a view that re-parses on the
     * revision number must not miss a whole-file replacement. It is not a
     * single-range edit a view can patch in place. */
    doc->edit_serial++;
    doc->edit_incremental = 0;
    doc->edit_start = 0;
    doc->edit_end_old = old_len;
    doc->edit_new_end = len;
    doc->revision++;
    return 1;
}

int yamd_doc_set_text(yamd_doc *doc, const char *text, size_t len) {
    if (!doc || (!text && len)) return 0;
    if (!yamd_utf8_valid(text, len)) return 0;
    return doc_replace_text(doc, text, len);
}

int yamd_doc_set_text_validated(yamd_doc *doc, const char *text, size_t len) {
    if (!doc || (!text && len)) return 0;
    return doc_replace_text(doc, text, len);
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
    if (ok) doc_cursors_collapse(doc);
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
        if (doc->caret == 0) return 0;
        start = yamd_grapheme_prev(yamd_doc_text(doc), doc->len, doc->caret);
        end = doc->caret;
    }
    if (implicit) {
        doc->open_txn = txn_new(doc, YAMD_MERGE_BACKSPACE);
        if (!doc->open_txn) return 0;
        doc->txn_open = 1;
    }
    ok = replace_range(doc, start, end, NULL, 0, 1);
    if (ok) doc_cursors_collapse(doc);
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
    if (start == end && len == 0) {
        doc_cursors_collapse(doc);
        return 1;
    }
    if (implicit) {
        doc->open_txn = txn_new(doc, YAMD_MERGE_NONE);
        if (!doc->open_txn) return 0;
        doc->txn_open = 1;
    }
    ok = replace_range(doc, start, end, text, len, 0);
    if (ok) doc_cursors_collapse(doc);
    if (implicit) yamd_doc_end_transaction(doc);
    return ok;
}

/* Stages a multi-cursor snapshot into the cursor set's own storage before an
 * undo/redo loop touches any piece: the text must never move and then be left
 * with the wrong cursors because a later allocation failed. Copies into the
 * existing array when its capacity suffices; returns the number of cursors
 * staged, or 0 when there is no multi-cursor snapshot (or no storage could be
 * grown), which tells the caller to restore the single caret/anchor instead. */
static size_t stage_cursors_restore(yamd_doc *doc, const yamd_caret_range *snap, size_t n) {
    yamd_caret_range *dst;
    if (!snap || n == 0) return 0;
    if (n > YAMD_MULTI_CARET_MAX) n = YAMD_MULTI_CARET_MAX;
    dst = (yamd_caret_range *)realloc(doc->cursors.items, n * sizeof *dst);
    if (!dst) return 0;
    doc->cursors.items = dst;
    doc->cursors.cap = n;
    memcpy(dst, snap, n * sizeof *dst);
    return n;
}

static void adopt_staged_cursors(yamd_doc *doc, size_t n) {
    doc->cursors.count = n;
    doc->caret = doc->cursors.items[0].caret;
    doc->anchor = doc->cursors.items[0].anchor;
}

int yamd_doc_undo(yamd_doc *doc) {
    yamd_txn *t;
    size_t i, staged;

    if (doc->txn_open || doc->undo_count == 0) return 0;
    t = doc->undo[doc->undo_count - 1];
    staged = stage_cursors_restore(doc, t->before_cursors, t->before_cursor_count);
    if (t->before_cursors && staged == 0) return 0;   /* nothing changed yet */
    doc->undo_count--;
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
    if (staged > 0) {
        adopt_staged_cursors(doc, staged);
    } else {
        doc->caret = t->caret_before;
        doc->anchor = t->anchor_before;
        doc_cursors_collapse(doc);
    }
    doc->modified = 1;
    doc->revision++;
    return 1;
}

int yamd_doc_redo(yamd_doc *doc) {
    yamd_txn *t;
    size_t i, staged;

    if (doc->txn_open || doc->redo_count == 0) return 0;
    t = doc->redo[doc->redo_count - 1];
    staged = stage_cursors_restore(doc, t->after_cursors, t->after_cursor_count);
    if (t->after_cursors && staged == 0) return 0;    /* nothing changed yet */
    doc->redo_count--;
    for (i = 0; i < t->count; i++) {
        const yamd_txn_edit *e = &t->edits[i];
        if (!apply_raw(doc, e->start, e->start + e->removed_len, e->inserted, e->inserted_len)) {
            txn_free(t);
            return 0;
        }
    }
    if (staged > 0) {
        adopt_staged_cursors(doc, staged);
    } else {
        doc->caret = t->caret_after;
        doc->anchor = t->anchor_after;
        doc_cursors_collapse(doc);
    }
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
        doc_cursors_collapse(doc);
        return;
    }
    if (doc->caret == 0) {
        doc_cursors_collapse(doc);
        return;
    }
    doc->caret = yamd_grapheme_prev(yamd_doc_text(doc), doc->len, doc->caret);
    doc->anchor = doc->caret;
    doc_cursors_collapse(doc);
}

void yamd_doc_right(yamd_doc *doc) {
    if (yamd_doc_has_selection(doc)) {
        size_t end = doc->caret > doc->anchor ? doc->caret : doc->anchor;
        doc->caret = doc->anchor = end;
        doc_cursors_collapse(doc);
        return;
    }
    if (doc->caret >= doc->len) {
        doc_cursors_collapse(doc);
        return;
    }
    doc->caret = yamd_grapheme_next(yamd_doc_text(doc), doc->len, doc->caret);
    doc->anchor = doc->caret;
    doc_cursors_collapse(doc);
}

void yamd_doc_to_end(yamd_doc *doc) {
    doc->caret = doc->len;
    doc->anchor = doc->len;
    doc_cursors_collapse(doc);
}

int yamd_doc_readonly(const yamd_doc *doc) {
    return doc && (doc->file_readonly || doc->readonly_user);
}

int yamd_doc_has_selection(const yamd_doc *doc) { return doc->caret != doc->anchor; }

int yamd_doc_selection(const yamd_doc *doc, size_t *start, size_t *end) {
    size_t lo, hi;
    if (!doc || doc->caret == doc->anchor) return 0;
    lo = doc->caret < doc->anchor ? doc->caret : doc->anchor;
    hi = doc->caret < doc->anchor ? doc->anchor : doc->caret;
    if (start) *start = lo;
    if (end) *end = hi;
    return 1;
}

void yamd_doc_select_all(yamd_doc *doc) {
    if (!doc) return;
    doc->anchor = 0;
    doc->caret = doc->len;
    doc_cursors_collapse(doc);
}

/* Shift+arrow: the active end moves and the anchor stays. This is the one
 * movement that must not collapse the selection first - that is what
 * yamd_doc_left/right do, and it is why a plain left after a selection goes to
 * the selection's edge instead of one character before the caret. */
void yamd_doc_extend(yamd_doc *doc, int dir) {
    const char *text;
    if (!doc || dir == 0) return;
    text = yamd_doc_text(doc);
    if (dir < 0) {
        if (doc->caret == 0) {
            doc_cursors_collapse(doc);
            return;
        }
        doc->caret = yamd_grapheme_prev(text, doc->len, doc->caret);
    } else {
        if (doc->caret >= doc->len) {
            doc_cursors_collapse(doc);
            return;
        }
        doc->caret = yamd_grapheme_next(text, doc->len, doc->caret);
    }
    doc_cursors_collapse(doc);
}

/* What a double click selects. Word characters are ASCII letters, digits,
 * underscore and every non-ASCII code point: CJK text has no spaces between
 * words, so a Chinese phrase is one word, which is the useful behaviour for a
 * Chinese editor. A run of spaces and tabs is a unit of its own; everything
 * else (punctuation, a line break) selects one grapheme. */
static int word_class(uint32_t cp) {
    if (cp == ' ' || cp == '\t') return 2;
    if (cp == '\n' || cp == '\r') return 0;
    if (cp < 0x80) {
        if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9') ||
            cp == '_')
            return 1;
        return 3;
    }
    return 1;
}

int yamd_doc_word_at(const yamd_doc *doc, size_t at, size_t *start, size_t *end) {
    const char *text;
    size_t lo, hi, g0 = 0;
    uint32_t cp = 0;
    int cls;

    if (!doc || !start || !end) return 0;
    text = yamd_doc_text(doc);
    if (at > doc->len) at = doc->len;
    if (at == doc->len) {
        if (at == 0) {
            *start = *end = 0;
            return 0;
        }
        g0 = yamd_grapheme_prev(text, doc->len, at);
    } else if (yamd_grapheme_is_boundary(text, doc->len, at)) {
        g0 = at;
    } else {
        /* Inside a cluster (a byte in the middle of a multi-byte character):
         * the cluster it falls in. */
        g0 = yamd_grapheme_prev(text, doc->len, at);
    }
    if (yamd_utf8_decode(text, doc->len, g0, &cp) <= 0) cp = '?';
    cls = word_class(cp);

    lo = g0;
    while (lo > 0) {
        size_t prev = yamd_grapheme_prev(text, doc->len, lo);
        uint32_t c = 0;
        if (prev >= lo) break;
        if (yamd_utf8_decode(text, doc->len, prev, &c) <= 0) break;
        if (word_class(c) != cls) break;
        lo = prev;
    }
    hi = yamd_grapheme_next(text, doc->len, g0);
    if (hi <= g0) hi = g0 + 1;
    while (hi < doc->len && cls != 0) {
        size_t next;
        uint32_t c = 0;
        if (yamd_utf8_decode(text, doc->len, hi, &c) <= 0) break;
        if (word_class(c) != cls) break;
        next = yamd_grapheme_next(text, doc->len, hi);
        if (next <= hi) break;
        hi = next;
    }
    *start = lo;
    *end = hi;
    return 1;
}

/* The Delete key: the mirror of backspace. With a selection both delete the
 * selection; without one, backspace takes the character before the caret and
 * this takes the character after it. */
int yamd_doc_delete(yamd_doc *doc) {
    size_t start = doc->caret, end = doc->anchor;
    int implicit = !doc->txn_open;
    int ok;

    if (start > end) {
        size_t t = start;
        start = end;
        end = t;
    }
    if (start == end) {
        if (doc->caret >= doc->len) return 0;
        start = doc->caret;
        end = yamd_grapheme_next(yamd_doc_text(doc), doc->len, doc->caret);
        if (end <= start) end = start + 1;
    }
    if (implicit) {
        doc->open_txn = txn_new(doc, YAMD_MERGE_DELETE);
        if (!doc->open_txn) return 0;
        doc->txn_open = 1;
    }
    ok = replace_range(doc, start, end, NULL, 0, 1);
    if (ok) doc_cursors_collapse(doc);
    if (implicit) yamd_doc_end_transaction(doc);
    return ok;
}

/* ---- multi-cursor (FR-WYS-024) ---- */

const yamd_caret_set *yamd_doc_cursors(const yamd_doc *doc) {
    return doc ? &doc->cursors : NULL;
}

int yamd_doc_set_cursors(yamd_doc *doc, const yamd_caret_set *set) {
    if (!doc || !set || set->count == 0 || set->count > YAMD_MULTI_CARET_MAX || !set->items) return 0;
    if (!yamd_caret_set_clone(&doc->cursors, set)) return 0;
    doc->caret = doc->cursors.items[0].caret;
    doc->anchor = doc->cursors.items[0].anchor;
    return 1;
}

typedef struct mc_entry {
    size_t lo, hi;       /* range in the buffer before the batch */
    size_t idx;          /* index in the caller's arrays (stable tie-break) */
    size_t len;          /* replacement length */
    size_t out_end;      /* offset just past the replacement, in the final text */
    const char *text;    /* replacement bytes (caller's pointer) */
} mc_entry;

static int mc_entry_cmp(const void *pa, const void *pb) {
    const mc_entry *a = (const mc_entry *)pa;
    const mc_entry *b = (const mc_entry *)pb;
    if (a->lo != b->lo) return a->lo < b->lo ? -1 : 1;
    if (a->hi != b->hi) return a->hi < b->hi ? -1 : 1;
    if (a->idx != b->idx) return a->idx < b->idx ? -1 : 1;
    return 0;
}

int yamd_doc_replace_many(yamd_doc *doc, const yamd_caret_set *ranges, const char *const *texts,
                          const size_t *text_lens) {
    const size_t none = (size_t)-1;
    size_t n, i, k, m = 0, real_count = 0, total_insert = 0;
    size_t min_start, max_end, old_len;
    ptrdiff_t delta_sum = 0;
    mc_entry *e = NULL;
    size_t *orig_map = NULL, *real_slot = NULL;
    yamd_pending_edit *pends = NULL;
    struct yamd_piece **nodes = NULL;
    yamd_caret_range *out = NULL;
    yamd_txn *t = NULL;
    int own_txn = 0, was_materialized, rc = 0;

    if (!doc || !ranges || !texts || !text_lens) return 0;
    n = ranges->count;
    if (n < 1 || n > YAMD_MULTI_CARET_MAX || !ranges->items) return 0;

    /* Validate everything before touching the document. */
    for (i = 0; i < n; i++) {
        size_t a = ranges->items[i].anchor, c = ranges->items[i].caret;
        size_t lo = a < c ? a : c, hi = a < c ? c : a;
        size_t len = text_lens[i];
        if (hi > doc->len) return 0;
        if (!is_boundary(doc, lo) || !is_boundary(doc, hi)) return 0;
        if (len && !texts[i]) return 0;
        if (len && !yamd_utf8_valid(texts[i], len)) return 0;
    }

    e = (mc_entry *)malloc(n * sizeof *e);
    orig_map = (size_t *)malloc(n * sizeof *orig_map);
    real_slot = (size_t *)malloc(n * sizeof *real_slot);
    out = (yamd_caret_range *)malloc(n * sizeof *out);
    if (!e || !orig_map || !real_slot || !out) goto done;

    for (i = 0; i < n; i++) {
        size_t a = ranges->items[i].anchor, c = ranges->items[i].caret;
        e[i].lo = a < c ? a : c;
        e[i].hi = a < c ? c : a;
        e[i].idx = i;
        e[i].len = text_lens[i];
        e[i].out_end = 0;
        e[i].text = texts[i];
    }
    qsort(e, n, sizeof *e, mc_entry_cmp);

    /* Sort by position, drop identical ranges (the first text wins), reject
     * overlaps. After sorting and dedup the accepted ranges are disjoint, so
     * checking against the previous accepted range is enough. */
    for (i = 0; i < n; i++) {
        mc_entry cur = e[i];
        if (m > 0 && e[m - 1].lo == cur.lo && e[m - 1].hi == cur.hi) {
            orig_map[cur.idx] = m - 1;
            continue;
        }
        if (m > 0 && cur.lo < e[m - 1].hi) goto done;
        orig_map[cur.idx] = m;
        e[m++] = cur;
    }

    /* Final offset of each replacement and the count of edits that change the
     * buffer at all (an empty insertion of nothing is only a cursor move). */
    for (k = 0; k < m; k++) {
        real_slot[k] = none;
        e[k].out_end = (size_t)((ptrdiff_t)e[k].lo + delta_sum + (ptrdiff_t)e[k].len);
        delta_sum += (ptrdiff_t)e[k].len - (ptrdiff_t)(e[k].hi - e[k].lo);
        if (e[k].len > 0 || e[k].hi > e[k].lo) {
            if (e[k].len > (size_t)-1 - total_insert) goto done;
            total_insert += e[k].len;
            real_slot[k] = real_count++;
        }
    }
    for (i = 0; i < n; i++) {
        size_t pos = e[orig_map[i]].out_end;
        out[i].anchor = pos;
        out[i].caret = pos;
    }
    min_start = e[0].lo;
    max_end = e[0].hi;
    for (k = 1; k < m; k++)
        if (e[k].hi > max_end) max_end = e[k].hi;

    /* Pre-allocate every piece node and every pending edit for the real edits
     * before the first piece is touched. From here to the apply loop nothing
     * modifies the document, so any failure aborts cleanly. */
    if (real_count > 0) {
        pends = (yamd_pending_edit *)calloc(real_count, sizeof *pends);
        nodes = (struct yamd_piece **)calloc(real_count * 3, sizeof *nodes);
        if (!pends || !nodes) goto done;
        for (i = 0; i < real_count * 3; i++) {
            nodes[i] = node_new(0, 0, 0);
            if (!nodes[i]) goto done;
        }
        for (k = 0; k < m; k++) {
            if (real_slot[k] == none) continue;
            if (!pending_prepare(&pends[real_slot[k]], doc, e[k].lo, e[k].hi, e[k].text, e[k].len))
                goto done;
        }
        if (!added_reserve(doc, doc->added_len + total_insert)) goto done;
    }

    if (!doc->open_txn) {
        doc->open_txn = txn_new(doc, YAMD_MERGE_MULTI_INPUT);
        if (!doc->open_txn) goto done;
        doc->txn_open = 1;
        own_txn = 1;
    }
    t = doc->open_txn;
    if (real_count > 0 && !txn_reserve(t, t->count + real_count)) goto done;

    if (real_count > 0) {
        seed_materialized(doc);
        was_materialized = doc->materialized;
        old_len = doc->len;
        /* Right-to-left: an edit to the right never changes a left range's
         * offsets, so every pending edit prepared above stays valid. */
        for (k = m; k > 0; k--) {
            size_t idx = k - 1, r;
            size_t piece_old_len;
            int wm;
            const char *ins_text;
            if (real_slot[idx] == none) continue;
            r = real_slot[idx];
            piece_old_len = doc->len;
            wm = doc->materialized;
            ins_text = pends[r].inserted;
            pieces_replace_prepared(doc, e[idx].lo, e[idx].hi, ins_text, e[idx].len,
                                    nodes[r * 3 + 0], nodes[r * 3 + 1], nodes[r * 3 + 2]);
            nodes[r * 3 + 0] = nodes[r * 3 + 1] = nodes[r * 3 + 2] = NULL;
            pending_append(t, &pends[r]);
            pends[r].removed = NULL;
            pends[r].inserted = NULL;
            (void)doc_after_replace(doc, e[idx].lo, e[idx].hi, ins_text, e[idx].len, wm,
                                    piece_old_len);
            doc_record_edit(doc, e[idx].lo, e[idx].hi, e[idx].len);
        }
        /* One dirty range spanning every edit, for views that patch their
         * parse in place (yamd_md_update takes a single range). */
        doc->edit_incremental = 1;
        doc->edit_start = min_start;
        doc->edit_end_old = max_end;
        doc->edit_new_end = (size_t)((ptrdiff_t)max_end + delta_sum);
        doc->modified = 1;
    }

    /* Adopt the mapped cursors (input order, primary first), normalised against
     * the new text: clamps, collapses duplicates, drops a duplicate of the
     * primary. The array is the one pre-allocated above, so this cannot fail. */
    free(doc->cursors.items);
    doc->cursors.items = out;
    doc->cursors.count = n;
    doc->cursors.cap = n;
    out = NULL;
    (void)yamd_caret_set_normalize(&doc->cursors, yamd_doc_text(doc), doc->len, 1);
    doc->caret = doc->cursors.items[0].caret;
    doc->anchor = doc->cursors.items[0].anchor;
    rc = 1;

done:
    if (pends) {
        for (i = 0; i < real_count; i++) pending_free(&pends[i]);
        free(pends);
    }
    if (nodes) {
        for (i = 0; i < real_count * 3; i++) free(nodes[i]);
        free(nodes);
    }
    if (own_txn) yamd_doc_end_transaction(doc);
    free(e);
    free(orig_map);
    free(real_slot);
    free(out);
    return rc;
}

/* ---- line index ---- */

static int line_index_build(yamd_doc *doc) {
    size_t starts_cap = 32;
    size_t *starts;
    size_t count = 0, i = 0;
    const char *text;

    if (!doc->materialized && !materialize(doc)) return 0;
    if (!doc->buf) return 0;
    text = doc->buf ? doc->buf : "";
    /* Fast path for LF and CRLF documents (no bare CR line breaks): memchr uses
     * vectorized scans, avoiding a scalar per-byte walk of a 10 MB buffer in the
     * first status-bar line/col query (~50 ms -> ~5 ms, TC-LAY-014). Falls back
     * to the exact byte walk if any bare CR is present. */
    if (doc->len > 4096) {
        const char *p = text;
        const char *end = text + doc->len;
        const char *nl;
        int has_bare_cr = 0;
        while ((p = (const char *)memchr(p, '\r', (size_t)(end - p))) != NULL) {
            if (p + 1 >= end || p[1] != '\n') { has_bare_cr = 1; break; }
            p++;
        }
        if (!has_bare_cr) {
            size_t *fast = (size_t *)malloc((doc->len / 32 + 64) * sizeof(size_t));
            size_t fcap = doc->len / 32 + 64, fcount = 1;
            if (fast) {
                const char *cur = text;
                fast[0] = 0;
                while ((nl = (const char *)memchr(cur, '\n', (size_t)(end - cur))) != NULL) {
                    if (nl + 1 < end) {
                        if (fcount == fcap) {
                            size_t ncap = fcap * 2;
                            size_t *grown = (size_t *)realloc(fast, ncap * sizeof(size_t));
                            if (!grown) { free(fast); fast = NULL; break; }
                            fast = grown;
                            fcap = ncap;
                        }
                        fast[fcount++] = (size_t)(nl + 1 - text);
                    }
                    cur = nl + 1;
                }
                if (fast) {
                    free(doc->line_starts);
                    doc->line_starts = fast;
                    doc->line_count = fcount;
                    doc->line_cap = fcap;
                    doc->line_valid = 1;
                    return 1;
                }
            }
        }
    }
    starts = (size_t *)malloc(starts_cap * sizeof *starts);
    if (!starts) return 0;
    starts[count++] = 0;
    while (i < doc->len) {
        size_t br = 0;
        if (text[i] == '\r')
            br = (i + 1 < doc->len && text[i + 1] == '\n') ? 2 : 1;
        else if (text[i] == '\n')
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
    base = yamd_doc_text(doc);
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
    /* A new path has no recorded file state yet; the next open or save
     * records the identity. */
    doc->identity.valid = 0;
    return 1;
}
