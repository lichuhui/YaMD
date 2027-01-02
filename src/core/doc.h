/* The document model. M0 delivered a UTF-8 buffer with a cursor and a
 * selection; M1 adds the line index and the transaction/undo history
 * (docs/04 §4.4.1, §4.4.7, docs/06 §6.5.2).
 *
 * The buffer is still one contiguous array. The piece table of docs/04
 * §4.4.1 replaces the storage behind this interface when the 1 MB editing
 * case (TC-TXT-011) is taken up; callers already use offsets rather than
 * pointers into the buffer, so that change stays local to doc.c.
 */
#ifndef YAMD_CORE_DOC_H
#define YAMD_CORE_DOC_H

#include <stddef.h>
#include <stdint.h>

#include "core/caret_set.h"
#include "core/encoding.h"

typedef enum yamd_eol {
    YAMD_EOL_LF = 0,     /* \n */
    YAMD_EOL_CRLF,       /* \r\n */
    YAMD_EOL_CR          /* \r */
} yamd_eol;

struct yamd_txn;
struct yamd_piece;

/* The file on disk at the moment the document was opened or last saved: its
 * size, its modification stamp and a digest of its bytes (docs/04 §4.4.2
 * "文件身份"). External-change detection compares the current file against
 * this; a save records it again. Invalid for a document that has never been
 * read from or written to a file. */
typedef struct yamd_file_identity {
    int valid;
    uint64_t size;
    int64_t mtime;      /* platform stamp; only equality is meaningful */
    uint64_t digest;    /* 64-bit FNV-1a of the raw file bytes */
} yamd_file_identity;

typedef struct yamd_doc {
    /* The materialized view: valid after yamd_doc_text(). `len` is always
     * authoritative; `buf` may be stale after an edit until it is asked for.
     * The piece table below owns the bytes (docs/04 §4.4.1). */
    char *buf;
    size_t len;
    size_t cap;
    size_t caret;        /* byte offset; always a character boundary */
    size_t anchor;       /* the other end of the selection; == caret when none */
    /* Multi-cursor set (FR-WYS-024). Element 0 is the primary cursor and
     * `caret`/`anchor` above always mirror it; a single-cursor document holds
     * exactly one element. The legacy single-cursor entry points below
     * (insert, backspace, delete, replace, left/right, select all, extend)
     * collapse the set back to the primary cursor, so a plain edit or click
     * can never leave stale extra cursors behind. */
    yamd_caret_set cursors;
    int modified;        /* changed since the last save */
    /* Ctrl+B with no selection arms a bold-input state instead of inserting a
     * bare "****"; the next text typed wraps in **...** cleanly. */
    int pending_bold;
    /* Read-only mode (docs/03 §3.4.2, FR-FILE-010, FR-WYS-019): the file on
     * disk is not writable (file_readonly), or the user turned the mode on
     * (readonly_user). Either one disables every edit command and input. */
    int file_readonly;
    int readonly_user;
    /* FR-IMG-004: remote image loading for this document only:
     * -1 follows the global setting, 0 forces off, 1 forces on. */
    int remote_images_mode;
    /* Bumped by every edit, save and undo. A view that re-parses on change
     * compares this number instead of memcmp'ing the buffer: a 10 MB document
     * compared per frame is the whole frame budget spent on "did it change". */
    unsigned revision;
    /* The last single buffer replacement, for a view that updates its parse
     * incrementally: edit_serial bumps once per buffer replacement, and when
     * `edit_incremental` is set every byte in [edit_start, edit_end_old) of
     * the previous text became [edit_start, edit_new_end) of the current one.
     * A view only uses it when it saw the immediately preceding serial;
     * anything else (a whole-file replace, several edits in one frame) leaves
     * edit_incremental clear or the serial gap tells the view to re-parse. */
    unsigned edit_serial;
    int edit_incremental;
    size_t edit_start, edit_end_old, edit_new_end;
    int bom;             /* the file had a UTF-8 byte order mark */
    yamd_encoding encoding; /* the file's encoding, preserved on save */
    yamd_eol eol;        /* the file's newline style, preserved on save */
    char *path;          /* absolute path, or NULL for a new document */
    yamd_file_identity identity; /* last seen file state, for external-change checks */

    /* Undo and redo (docs/04 §4.4.7). Each stack entry is one transaction;
     * only doc.c knows its shape. */
    struct yamd_txn **undo;
    size_t undo_count, undo_cap;
    size_t undo_bytes;
    struct yamd_txn **redo;
    size_t redo_count, redo_cap;
    struct yamd_txn *open_txn;
    int txn_open;
    size_t undo_limit_steps;
    size_t undo_limit_bytes;

    /* Piece table: the original text and an append-only store for insertions.
     * A piece names one range in one of the two; edits only change pieces.
     * `pieces` is the root of a treap ordered by text position, with subtree
     * byte counts, so finding and splitting an offset are O(log n). */
    char *original;
    size_t original_len, original_cap;
    char *added;
    size_t added_len, added_cap;
    struct yamd_piece *pieces;
    int materialized;

    /* Line index (docs/04 §4.4.1): the byte offset of each line's first
     * character, rebuilt lazily after an edit. A break is CRLF, LF or CR; a
     * trailing break does not open an extra line. */
    size_t *line_starts;
    size_t line_count, line_cap;
    int line_valid;
} yamd_doc;

void yamd_doc_init(yamd_doc *doc);
void yamd_doc_free(yamd_doc *doc);

/* The document's text as one contiguous, NUL-terminated buffer. The first call
 * after an edit materializes the piece table into `buf`; callers that only
 * need a range should not hold the pointer across an edit. */
const char *yamd_doc_text(const yamd_doc *doc);

/* Replaces the buffer, as opening a file does. The caret goes to the start and
 * the undo history is cleared. */
int yamd_doc_set_text(yamd_doc *doc, const char *text, size_t len);

/* The same, for a caller that has already established that `text` is UTF-8 -
 * file_open validates the bytes to decide the encoding before it gets here, and
 * a second scan of the same 10 MB is 30 ms of the open (TC-LAY-014). Nothing
 * else about the replacement changes, including the return convention: 1 on
 * success. A caller that has not validated must call yamd_doc_set_text. */
int yamd_doc_set_text_validated(yamd_doc *doc, const char *text, size_t len);

/* Inserts UTF-8 text at the caret and puts the caret after it. Returns false,
 * leaving the document untouched, when the text is not valid UTF-8. */
int yamd_doc_insert(yamd_doc *doc, const char *text, size_t len);

/* Deletes the selection, or the character before the caret when there is no
 * selection. Returns false when there is nothing to delete. */
int yamd_doc_backspace(yamd_doc *doc);

/* The Delete key: the selection, or the character after the caret. */
int yamd_doc_delete(yamd_doc *doc);

/* Replaces [start, end) with text without moving the caret past the edit:
 * a position before the range keeps its distance, a position inside it is
 * clamped to the end of the inserted text (TC-TXT-008). Both boundaries must
 * be character boundaries; otherwise the document is left untouched. */
int yamd_doc_replace(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len);

/* Groups all edits until the matching end into one undo step. A transaction
 * with no successful edit is discarded. */
void yamd_doc_begin_transaction(yamd_doc *doc);
void yamd_doc_end_transaction(yamd_doc *doc);

/* ---- multi-cursor (FR-WYS-024) ---- */

/* The document's current cursor set. Never NULL; holds at least the primary
 * cursor, and items[0] mirrors doc->caret/doc->anchor. */
const yamd_caret_set *yamd_doc_cursors(const yamd_doc *doc);

/* Replaces the cursor set with `set` (copied) and mirrors items[0] into
 * doc->caret/doc->anchor. Fails, leaving the document untouched, when the set
 * is empty, holds more than YAMD_MULTI_CARET_MAX cursors, or is out of memory.
 * The caller is expected to have normalised `set` against the document text. */
int yamd_doc_set_cursors(yamd_doc *doc, const yamd_caret_set *set);

/* Applies N range replacements as ONE undo step (one transaction, one burst of
 * edits), built for multi-cursor typing, deletion and paste:
 *   - ranges[i] replaces [min(anchor,caret), max(anchor,caret)) with
 *     texts[i] (length text_lens[i]); an empty range is an insertion point;
 *   - every endpoint must be at a character boundary and within the text, and
 *     every text must be valid UTF-8 (an empty text may be NULL);
 *   - identical ranges are deduplicated (the first text wins), and after
 *     deduplication an overlap - including an insertion point strictly inside
 *     another selection - returns 0 with the document untouched; ranges that
 *     only touch at an endpoint are allowed;
 *   - every edit is pre-allocated before the first piece is touched, so an
 *     allocation failure, an invalid range or an overlap leaves the text and
 *     the undo history exactly as they were;
 *   - edits are applied right-to-left; the document exposes the whole span
 *     [min start, max end) as one dirty range (edit_start/end_old/new_end);
 *   - each cursor ends after the text that replaced its own range (a non-empty
 *     selection collapses to a point), the result keeps the input order with
 *     the primary cursor first and is normalised against the new text;
 *   - the transaction's merge key lets consecutive pure-insertion bursts over
 *     the same N > 1 cursors fold into one undo step (plan D4); a burst with a
 *     deletion or a non-typing caller transaction never merges;
 *   - a batch whose replacements are all empty insertions of nothing records
 *     no undo step at all.
 * When the document already has an open transaction (yamd_doc_begin_transaction)
 * the edits join it and are not committed here. Returns 1 on success. */
int yamd_doc_replace_many(yamd_doc *doc, const yamd_caret_set *ranges,
                          const char *const *texts, const size_t *text_lens);

int yamd_doc_undo(yamd_doc *doc);
int yamd_doc_redo(yamd_doc *doc);
int yamd_doc_can_undo(const yamd_doc *doc);
int yamd_doc_can_redo(const yamd_doc *doc);

/* History limits; 0 means no limit. The defaults are 2000 steps and 32 MB
 * (docs/04 §4.4.7). */
void yamd_doc_set_undo_limit(yamd_doc *doc, size_t steps, size_t bytes);

/* Moves the caret one grapheme cluster left, dropping any selection
 * (TC-TXT-004). */
void yamd_doc_left(yamd_doc *doc);
/* Moves the caret one grapheme cluster right, dropping any selection. */
void yamd_doc_right(yamd_doc *doc);
/* Moves the caret to the end of the buffer. */
void yamd_doc_to_end(yamd_doc *doc);

/* True when the selection is non-empty. */
int yamd_doc_has_selection(const yamd_doc *doc);

/* Is this document read-only right now: the file is not writable or the user
 * turned read-only mode on? */
int yamd_doc_readonly(const yamd_doc *doc);

/* The selection in document order: returns 1 with *start < *end, or 0 (and
 * leaves both alone) when there is none. */
int yamd_doc_selection(const yamd_doc *doc, size_t *start, size_t *end);

/* Selects the whole document. */
void yamd_doc_select_all(yamd_doc *doc);

/* Moves the caret one grapheme left (`dir` < 0) or right keeping the anchor -
 * what Shift+arrow does. The plain moves above drop a selection instead. */
void yamd_doc_extend(yamd_doc *doc, int dir);

/* The word a double click at `at` selects: word characters (ASCII letters,
 * digits, underscore, and every non-ASCII code point - CJK has no spaces
 * between words), a run of spaces and tabs, or one grapheme for anything else.
 * Returns 0 only when the arguments are missing. */
int yamd_doc_word_at(const yamd_doc *doc, size_t at, size_t *start, size_t *end);

/* Line index: lines are 1-based; an invalid line returns the buffer length
 * from yamd_doc_line_start. The column counts characters, not bytes. */
int yamd_doc_line_count(const yamd_doc *doc);
size_t yamd_doc_line_start(const yamd_doc *doc, int line);
void yamd_doc_line_col(const yamd_doc *doc, size_t offset, int *line, int *col);

/* Sets the path (copied) and clears the modified flag. */
int yamd_doc_set_path(yamd_doc *doc, const char *path);

/* Test seam: the allocation after `n` successful ones in doc.c fails once.
 * -1 disables it. The product never calls this. */
void yamd_doc_test_fail_alloc_after(int n);

#endif /* YAMD_CORE_DOC_H */
