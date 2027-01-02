/* Multi-cursor set (FR-WYS-024).
 *
 * A yamd_caret_set is an ordered list of cursors, each a pair of byte offsets
 * (anchor, caret) where anchor == caret means a point cursor. Element 0 is the
 * primary cursor; yamd_doc mirrors it into its legacy `caret`/`anchor` fields,
 * so every single-cursor code path keeps working while a set with more than
 * one element is active.
 *
 * The set only stores and normalises the ranges. Applying them to the document
 * is yamd_doc_replace_many (core/doc.h), which also owns the one-batch edits
 * that multi-cursor typing, deletion and paste share.
 *
 * Containers here use the plain allocator: they are bookkeeping for the shell
 * and are never reached by the document's test-only allocation-failure seam.
 */
#ifndef YAMD_CORE_CARET_SET_H
#define YAMD_CORE_CARET_SET_H

#include <stddef.h>

/* Upper bound on active cursors. A paste or an input event beyond this is
 * refused rather than silently truncated. */
#define YAMD_MULTI_CARET_MAX 4096

/* One cursor: `anchor` is the fixed end of the selection, `caret` the moving
 * end. Both are byte offsets at character boundaries. */
typedef struct yamd_caret_range {
    size_t anchor;
    size_t caret;
} yamd_caret_range;

typedef struct yamd_caret_set {
    yamd_caret_range *items;
    size_t count;
    size_t cap;
} yamd_caret_set;

/* An empty set with no allocation. */
void yamd_caret_set_init(yamd_caret_set *set);
void yamd_caret_set_free(yamd_caret_set *set);

/* Makes sure `need` elements fit. Fails (returns 0) when `need` exceeds
 * YAMD_MULTI_CARET_MAX or the allocator is out of memory. */
int yamd_caret_set_reserve(yamd_caret_set *set, size_t need);

/* Replaces the whole set with the single cursor (anchor, caret). Succeeds
 * without allocating when the set already owns storage. */
int yamd_caret_set_clear_to_single(yamd_caret_set *set, size_t anchor, size_t caret);

/* An independent copy of `src` (its own array; never shares storage). Fails
 * when `src` holds more than YAMD_MULTI_CARET_MAX cursors. On failure `dst` is
 * left untouched. */
int yamd_caret_set_clone(yamd_caret_set *dst, const yamd_caret_set *src);

/* Sorts cursors by min(anchor, caret) ascending, stable (ties keep their
 * relative order; the secondary key is max(anchor, caret)). Does not clamp or
 * remove anything - yamd_doc_replace_many sorts its own range copy with this. */
int yamd_caret_set_sort_ranges(yamd_caret_set *set);

/* Normalises the set against `text` (length `len`, may be NULL when len is 0):
 * 1. each endpoint is clamped to [0, len] and snapped down to the start of the
 *    character it falls inside (an offset in the middle of a UTF-8 sequence
 *    moves back to that sequence's first byte);
 * 2. cursors are sorted by min(anchor, caret) ascending, stable;
 * 3. cursors with the same [min, max) range are deduplicated (the first one
 *    in stable order wins);
 * 4. an empty set becomes the single cursor (0, 0).
 * With `preserve_primary` set, items[0] stays the primary cursor in slot 0:
 * only items[1..] are sorted, and an item with the same range as items[0] is
 * dropped. Returns 0 when the set exceeds YAMD_MULTI_CARET_MAX (untouched). */
int yamd_caret_set_normalize(yamd_caret_set *set, const char *text, size_t len,
                             int preserve_primary);

/* ---- multi-cursor paste distribution (FR-WYS-024, plan D7) ---- */

typedef enum yamd_mc_paste_mode {
    YAMD_MC_PASTE_BROADCAST = 0, /* the whole text goes to every cursor */
    YAMD_MC_PASTE_PER_LINE = 1   /* line i (in document cursor order) goes to cursor i */
} yamd_mc_paste_mode;

/* One slice of the pasted text: points into the caller's buffer, never owned. */
typedef struct yamd_mc_paste_line {
    const char *ptr;
    size_t len;
} yamd_mc_paste_line;

typedef struct yamd_mc_paste_plan {
    yamd_mc_paste_mode mode;
    yamd_mc_paste_line *lines; /* one entry for BROADCAST, cursor_count for PER_LINE */
    size_t count;
} yamd_mc_paste_plan;

/* Plans how pasted text is distributed over `cursor_count` cursors. `text`
 * (length `len`) must already have its line breaks normalised to the
 * document's EOL, which is passed as `eol`/`eol_len` (e.g. "\r\n", 2).
 * When cursor_count > 1 and `text`, after removing exactly one trailing EOL
 * when present, splits on EOL into exactly cursor_count lines (and
 * cursor_count > 1), the plan is PER_LINE: lines[i] is the i-th line in
 * document order (the break itself is not part of the slice). Otherwise the
 * plan is BROADCAST: one slice covering all of `text` (also for empty text or
 * a single cursor).
 * The slices borrow `text`, which must outlive the plan. Returns 1 on success
 * (free the plan with yamd_mc_paste_plan_free), 0 on allocation failure, bad
 * arguments, or cursor_count > YAMD_MULTI_CARET_MAX (plan left empty). */
int yamd_multicaret_paste_plan(const char *text, size_t len, const char *eol, size_t eol_len,
                               size_t cursor_count, yamd_mc_paste_plan *out);
void yamd_mc_paste_plan_free(yamd_mc_paste_plan *plan);

#endif /* YAMD_CORE_CARET_SET_H */
