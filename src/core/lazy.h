/* Lazy layout and the height index (docs/06 §6.5.4, TC-LAY-009/010).
 *
 * yamd_layout_document lays out every block of a document. That is fine for a
 * page and wrong for a 10 MB file: opening one must not cost fifty thousand
 * blocks of work before the first screen can be drawn. This module owns the
 * other half of the read-only path. A document is a list of top-level blocks;
 * each block has a height, measured if it has been laid out and estimated from
 * its source lines if it has not; a viewport is a scroll offset into that list.
 * Only the blocks within one screen above the viewport and one screen below it
 * get boxes. Everything else is a number.
 *
 * The two invariants of docs/06 §6.3.5 are the acceptance criteria:
 *
 *   I4  every block in view has a layout, and adjacent blocks are contiguous;
 *   I7  the document height is the sum of the block heights, measured for a
 *       laid-out block and estimated for the rest.
 *
 * I7 is honoured with one deliberate extension: a block that has been measured
 * keeps its measured height after its box is released. Forgetting the number
 * would make the document height depend on scroll history - scroll down, and
 * the document shrinks - which is the jumping TC-LAY-010 forbids. So in this
 * module "estimated" means "never measured", not "not on screen right now".
 *
 * A viewport here is a number, not a window: no clock, no font file, no
 * drawing, so the whole thing runs in a plain process and its numbers are
 * reproducible.
 */
#ifndef YAMD_CORE_LAZY_H
#define YAMD_CORE_LAZY_H

#include "core/display.h"
#include "core/layout.h"

#ifdef __cplusplus
extern "C" {
#endif

struct yamd_md_document;

typedef struct yamd_lazy_doc yamd_lazy_doc;

/* Builds the index for `doc` and lays out the first screen. `viewport_height`
 * is the visible height in points. Returns NULL when `doc` is missing or an
 * allocation fails; the caller frees the result with yamd_lazy_free.
 *
 * The document is not const because laying a block out may have to parse its
 * inlines first: a document parsed with `defer_inlines` is a tree of blocks
 * whose leaves hold text but no children, and the index is the thing that knows
 * which blocks are about to be needed (yamd_md_ensure_inlines).
 *
 * Changing the content width invalidates every measurement (a paragraph can
 * wrap differently), so a width change builds a new index instead of patching
 * this one. Only the height is adjustable on a live index. */
yamd_lazy_doc *yamd_lazy_new(struct yamd_md_document *doc,
                             const yamd_layout_options *options, double viewport_height);
void yamd_lazy_free(yamd_lazy_doc *doc);

/* Scrolls to `scroll_y` (distance from the document top to the viewport top),
 * clamped to the document, and lays out what the new viewport needs. */
int yamd_lazy_scroll(yamd_lazy_doc *doc, double scroll_y);

/* The viewport height changed (window resize). */
int yamd_lazy_set_viewport(yamd_lazy_doc *doc, double viewport_height);

/* Re-runs the index: lays out what the current viewport needs and releases what
 * it no longer needs. yamd_lazy_scroll and yamd_lazy_set_viewport call it.
 * The index belongs to one version of the tree: after an edit that adds or
 * removes blocks, build a new one (the count and the order are fixed here). */
int yamd_lazy_update(yamd_lazy_doc *doc);

/* Applies one single-range edit to an existing index: `doc->md` has already
 * been updated in place (`yamd_md_update`) for replacing [edit_start,
 * edit_end_old) with the bytes now ending at `new_end`. Unchanged blocks keep
 * their measured heights and boxes; only the re-parsed region is laid out
 * again, and the suffix boxes have their source offsets shifted. Returns 0 on
 * success, -1 when the index cannot be patched (the caller rebuilds). */
int yamd_lazy_sync_edit(yamd_lazy_doc *doc, size_t edit_start, size_t edit_end_old,
                        size_t new_end);

/* Drops the cached box of one block (its height stays until it is measured
 * again). Used when the marker-expansion state changes for the caret's block
 * without rebuilding every other block's layout. */
void yamd_lazy_invalidate_block(yamd_lazy_doc *doc, int index);

/* Updates the marker-expansion state the next re-laid block is laid out with.
 * The index owns a copy of the layout options; invalidated blocks must see the
 * new caret, not the one from when the index was built. */
void yamd_lazy_set_expand(yamd_lazy_doc *doc, size_t caret, int show);

/* The scroll offset actually in effect, which is not always the one passed to
 * yamd_lazy_scroll: clamping moves it at the document's ends, and scroll
 * anchoring moves it when a block above the viewport is measured. */
double yamd_lazy_scroll_y(const yamd_lazy_doc *doc);

/* The sum of the block heights (invariant I7). */
double yamd_lazy_total_height(const yamd_lazy_doc *doc);

/* Reserves `tail` points below the last block for lines that belong to no
 * block - the blank lines after it, where Enter at the end of the last block
 * leaves the caret. The scroll clamp and the reported total include it. */
void yamd_lazy_set_tail(yamd_lazy_doc *doc, double tail);

int yamd_lazy_block_count(const yamd_lazy_doc *doc);

/* How many blocks currently hold a box - the number TC-LAY-009 bounds. */
int yamd_lazy_laid_count(const yamd_lazy_doc *doc);

/* The blocks that hold a box, as the half-open range [lo, hi).
 *
 * A painter walks this range, not the document: `yamd_lazy_block_box` answers
 * NULL for every block outside it, so asking all of them costs one call per
 * block to learn nothing. On the 10 MB document that is 118,000 calls to paint
 * 39 blocks - 34 ms of a 16.7 ms frame (TC-LAY-013). The range is exactly the
 * set the index keeps boxes for, so walking it paints everything that exists.
 */
void yamd_lazy_visible_range(const yamd_lazy_doc *doc, int *lo, int *hi);

/* A block's top and its height, both in document coordinates. The height is
 * the block's contribution to the document: the distance from this block's top
 * to the next one's, which is its box plus the space between them. The first
 * block has no space above it and the last block has no next top, so the sum of
 * the heights is the document height - the same number a fully laid-out column
 * reports. Both return 0 for an index out of range. */
double yamd_lazy_block_top(const yamd_lazy_doc *doc, int index);
double yamd_lazy_block_height(const yamd_lazy_doc *doc, int index);

/* Non-zero once the block's height is a measurement rather than an estimate. */
int yamd_lazy_block_measured(const yamd_lazy_doc *doc, int index);

/* The block's box, or NULL when it is outside the kept range (or its type is
 * not laid out yet). The box belongs to the index. */
const yamd_box *yamd_lazy_block_box(const yamd_lazy_doc *doc, int index);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_LAZY_H */
