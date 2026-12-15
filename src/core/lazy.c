#include "core/lazy.h"

#include "core/md.h"

#include <stdlib.h>
#include <string.h>

/* One screen of context above the viewport and one below.
 *
 * Above, so the block at the top of the screen has a measured height: without
 * it the reader has scrolled to a place whose position is still an estimate,
 * and the content slides as soon as the estimate is replaced.
 * Below, so a scroll step does not have to stop and lay out before drawing.
 * This is the "上下各一屏" of TC-LAY-009 - the bound is a policy, not an
 * accident of the loop. */
#define LAZY_CONTEXT_SCREENS 1.0

struct yamd_lazy_doc {
    yamd_layout_options options;
    /* The tree, so a block's inlines can be parsed when its box is needed.
     * Non-const on purpose: a deferred parse materializes them in place. */
    yamd_md_document *md;
    const char *src;            /* the parsed source, for the line estimate */
    size_t src_len;
    yamd_md_node **nodes;       /* top-level blocks, in document order */
    yamd_box **boxes;           /* NULL when released or never laid out */
    double *advance;            /* this block's top to the next block's top */
    double *tops;               /* prefix sums of `advance` */
    unsigned char *measured;    /* `advance` is a measurement, not an estimate */
    unsigned char *center;      /* inside a `<div align="center">` wrapper */
    int count;
    int laid;
    double viewport;
    double scroll;
    double total;
    /* The caller asked for the end of the document (or past it), so the viewport
     * stays pinned there while the document's height changes. */
    int pinned_bottom;
};

/* A block's height before it is laid out: one line per source line at the
 * document's line box, with no margins. Both halves of that sentence are
 * approximations on purpose - a five-line paragraph can set in three lines, and
 * the margins depend on the block type - because the only things an estimate
 * has to be are close enough that the scrollbar does not look wrong, and cheap
 * enough to compute for fifty thousand blocks in one pass. A measurement
 * replaces it as soon as the block comes within a screen of the viewport. */
static double lazy_estimate_span(const yamd_lazy_doc *doc, size_t begin, size_t end) {
    double lines = 0.0;
    double line = doc->options.font_size * doc->options.line_height;
    const char *at;
    const char *stop;

    /* A bounds check, not a policy: the parser keeps every node inside the
     * source. Reading past the buffer would be the one way an estimate could
     * crash the editor, which is not a way it should fail. */
    if (end > doc->src_len) end = doc->src_len;
    if (begin > end) begin = end;
    /* memchr, not a byte loop: this runs once per block at open - 118,000 times
     * over 10 MB of source - and the library's scan is vectorized while a C
     * loop over the same bytes is not (36 ms of the open, TC-LAY-014). */
    at = doc->src + begin;
    stop = doc->src + end;
    for (; (at = (const char *)memchr(at, '\n', (size_t)(stop - at))) != NULL; at++) lines += 1.0;
    /* A range that ends on the newline of its last line holds one line more
     * than it holds newlines; a range that ends mid-line needs no adjustment.
     * Counting "newlines + 1" instead - the obvious way - makes every paragraph
     * two lines tall, because a paragraph's range owns its trailing newline:
     * that newline is the structure between blocks, not a line of its own. */
    if (end > begin && doc->src[end - 1] != '\n') lines += 1.0;
    return lines * line;
}

static void lazy_reindex(yamd_lazy_doc *doc) {
    double cursor = 0.0;
    int i;

    for (i = 0; i < doc->count; i++) {
        doc->tops[i] = cursor;
        cursor += doc->advance[i];
    }
    doc->total = cursor;
}

/* The first index whose bottom is below `y`, or `count` when there is none. A
 * block straddling `y` counts: half of it is on screen, so it needs a box. */
static int lazy_first_below(const yamd_lazy_doc *doc, double y) {
    int lo = 0;
    int hi = doc->count;

    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (doc->tops[mid] + doc->advance[mid] > y) hi = mid;
        else lo = mid + 1;
    }
    return lo;
}

/* The first index whose top is at or below `y`, or `count` when there is
 * none. A block starting exactly at the bottom edge of the range is outside it:
 * nothing of it would be drawn. */
static int lazy_first_at(const yamd_lazy_doc *doc, double y) {
    int lo = 0;
    int hi = doc->count;

    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (doc->tops[mid] >= y) hi = mid;
        else lo = mid + 1;
    }
    return lo;
}

/* The blocks the viewport needs: [lo, hi). */
static void lazy_range(const yamd_lazy_doc *doc, int *lo, int *hi) {
    double from = doc->scroll - doc->viewport * LAZY_CONTEXT_SCREENS;
    double to = doc->scroll + doc->viewport * (1.0 + LAZY_CONTEXT_SCREENS);

    /* `lo <= hi` holds without a guard: a block whose bottom is past `from` has
     * its top before it, and `to >= from` (the viewport is not negative), so the
     * two searches cannot cross. */
    *lo = lazy_first_below(doc, from);
    *hi = lazy_first_at(doc, to);
}

static void lazy_clamp(yamd_lazy_doc *doc) {
    double last = doc->total - doc->viewport;

    if (last < 0.0) last = 0.0;
    if (doc->scroll < 0.0) doc->scroll = 0.0;
    if (doc->scroll > last) doc->scroll = last;
}

/* Keeps a reader who is at the end of the document at the end.
 *
 * Clamping only pulls the viewport back inside the document, so on its own it
 * lets a reader who was pinned at the bottom drift away: measuring a block above
 * them adds height to the document, scroll anchoring keeps the content still by
 * moving the viewport, and the bottom edge is now a band of nothing. Pinning is
 * the other half of the same rule - the thing under the cursor keeps its place,
 * and at the very end "its place" is the last line, still touching the bottom. */
static void lazy_pin(yamd_lazy_doc *doc) {
    double last;

    if (!doc->pinned_bottom) return;
    last = doc->total - doc->viewport;
    if (last < 0.0) last = 0.0;
    doc->scroll = last;
}

/* The index's notion of a block's height: from this block's top to the next
 * block's top, which is the box plus the space below it and the next block's
 * space above it - exactly what core/layout.c's stacker adds. The first block
 * has no space above it (the document does not open with a band) and the last
 * block has no next top, so its bottom is the document's bottom and the space
 * below it is not counted: that keeps the total equal to a full column's
 * height, instead of a height plus one trailing band nobody draws. */
static double lazy_span(const yamd_lazy_doc *doc, int index, const yamd_box *box) {
    double span = box->h + (index > 0 ? box->margin_top : 0.0);

    if (index + 1 < doc->count) span += box->margin_bottom;
    return span;
}

/* Lays out every block of the current range that has no box. Returns 1 when at
 * least one *estimate* was replaced by a measurement, which changes the blocks
 * below it and therefore the range: the caller loops until it is 0. Returns -1
 * when a block could not be laid out at all (memory).
 *
 * The caller's loop terminates because `measured` only ever goes from 0 to 1,
 * and the function returns 1 only when it set one - so each pass that asks for
 * another one has retired a block for good. */
static int lazy_measure(yamd_lazy_doc *doc) {
    int lo = 0;
    int hi = 0;
    int i;
    int changed = 0;
    double shift = 0.0; /* how far this pass has moved the blocks after it */

    lazy_range(doc, &lo, &hi);
    for (i = lo; i < hi; i++) {
        yamd_box *box = NULL;
        double before;
        double top;
        int rc;

        if (doc->boxes[i]) continue;
        /* A document parsed with `defer_inlines` holds blocks with text and no
         * children; laying one out then would give a box with no words in it
         * and a height of one line. Ask for the inlines here - for the screen's
         * blocks, not the document's - and the parse is paid where it is used
         * (TC-LAY-014). This is a no-op for an eager parse. */
        if (yamd_md_ensure_inlines(doc->md, doc->nodes[i]) != 0) return -1;
        rc = yamd_layout_block(doc->md, doc->nodes[i], &doc->options, &box);
        if (rc < 0) return -1;
        if (rc > 0) continue; /* type not laid out yet: the estimate stands */
        if (doc->center[i]) yamd_layout_center_box(box, doc->options.width);
        if (!doc->measured[i]) {
            before = doc->advance[i];
            doc->advance[i] = lazy_span(doc, i, box);
            doc->measured[i] = 1;
            changed = 1;
            /* Scroll anchoring: this block starts above the viewport's top edge,
             * so measuring it moved everything below it - the screen included.
             * Move the viewport with it. A block that starts inside the viewport
             * is left alone: it grows downward, and what is above it stays put.
             * The test for "above" is the block's top, not its bottom: a block
             * straddling the top edge still moves the content under the reader
             * when its height changes.
             *
             * `tops[i] + shift` is this block's top as of right now, before the
             * blocks below it move. */
            top = doc->tops[i] + shift;
            if (top < doc->scroll) doc->scroll += doc->advance[i] - before;
            shift += doc->advance[i] - before;
        }
        doc->boxes[i] = box;
        doc->laid++;
    }
    if (changed) lazy_reindex(doc);
    return changed;
}

/* Drops the boxes the viewport no longer needs and puts the rest at their
 * document position. The heights stay: see the note in core/lazy.h. */
static void lazy_place(yamd_lazy_doc *doc) {
    int lo = 0;
    int hi = 0;
    int i;

    lazy_range(doc, &lo, &hi);
    for (i = 0; i < doc->count; i++) {
        if (i >= lo && i < hi) {
            if (doc->boxes[i]) {
                doc->boxes[i]->x = 0.0;
                doc->boxes[i]->y = doc->tops[i];
                if (doc->center[i]) yamd_layout_center_box(doc->boxes[i], doc->options.width);
            }
            continue;
        }
        if (doc->boxes[i]) {
            yamd_box_free(doc->boxes[i]);
            doc->boxes[i] = NULL;
            doc->laid--;
        }
    }
}

int yamd_lazy_update(yamd_lazy_doc *doc) {
    if (!doc) return -1;
    /* A document with no blocks is not a special case: the range comes back
     * empty, the loops do not run, and the clamp still puts the offset at 0 -
     * which is why there is no early return here. Returning early left an empty
     * document scrolled to wherever the caller asked. */
    for (;;) {
        int rc;
        /* Clamp first: measuring changes the total, so the viewport may have to
         * move back inside the document, and the range has to be the one the
         * reader will actually see. */
        lazy_clamp(doc);
        lazy_pin(doc);
        rc = lazy_measure(doc);
        if (rc < 0) return -1;
        if (rc == 0) break;
    }
    lazy_place(doc);
    return 0;
}

yamd_lazy_doc *yamd_lazy_new(yamd_md_document *md_doc, const yamd_layout_options *options,
                             double viewport_height) {
    yamd_layout_options defaults;
    yamd_lazy_doc *doc;
    yamd_md_node *root;
    int count = 0, i;

    if (!md_doc) return NULL;
    if (!options) {
        yamd_layout_options_init(&defaults);
        options = &defaults;
    }
    root = yamd_md_root(md_doc);
    if (!root) return NULL;
    /* The blocks come from the parser's dense arrays, not from the tree: the
     * pointer chase through 118,000 `next` links is a cache miss each, and at
     * open the index has to walk every block (TC-LAY-014). */
    count = yamd_md_block_count(md_doc);

    doc = (yamd_lazy_doc *)calloc(1, sizeof *doc);
    if (!doc) return NULL;
    doc->options = *options;
    doc->md = md_doc;
    doc->src = yamd_md_source(md_doc, &doc->src_len);
    doc->viewport = viewport_height > 0.0 ? viewport_height : 0.0;
    doc->count = count;
    if (count > 0) {
        doc->nodes = (yamd_md_node **)calloc((size_t)count, sizeof *doc->nodes);
        doc->boxes = (yamd_box **)calloc((size_t)count, sizeof *doc->boxes);
        doc->advance = (double *)calloc((size_t)count, sizeof *doc->advance);
        doc->tops = (double *)calloc((size_t)count, sizeof *doc->tops);
        doc->measured = (unsigned char *)calloc((size_t)count, sizeof *doc->measured);
        doc->center = (unsigned char *)calloc((size_t)count, sizeof *doc->center);
        if (!doc->nodes || !doc->boxes || !doc->advance || !doc->tops || !doc->measured ||
            !doc->center) {
            yamd_lazy_free(doc);
            return NULL;
        }
        {
            int center_depth = 0;
            for (i = 0; i < count; i++) {
                size_t start = 0, end = 0;
                int tag;
                doc->nodes[i] = yamd_md_block_at(md_doc, i, &start, &end);
                tag = yamd_layout_html_center_tag(doc->nodes[i]);
                if (tag > 0) {
                    center_depth++;
                    doc->advance[i] = 0.0;
                    doc->measured[i] = 1;
                    continue;
                }
                if (tag < 0 && center_depth > 0) {
                    center_depth--;
                    doc->advance[i] = 0.0;
                    doc->measured[i] = 1;
                    continue;
                }
                doc->center[i] = center_depth > 0;
                doc->advance[i] = lazy_estimate_span(doc, start, end);
            }
        }
        lazy_reindex(doc);
    }
    if (yamd_lazy_update(doc) != 0) {
        yamd_lazy_free(doc);
        return NULL;
    }
    return doc;
}

void yamd_lazy_free(yamd_lazy_doc *doc) {
    int i;

    if (!doc) return;
    if (doc->boxes) {
        for (i = 0; i < doc->count; i++) yamd_box_free(doc->boxes[i]);
    }
    free(doc->nodes);
    free(doc->boxes);
    free(doc->advance);
    free(doc->tops);
    free(doc->measured);
    free(doc->center);
    free(doc);
}

int yamd_lazy_scroll(yamd_lazy_doc *doc, double scroll_y) {
    double last;

    if (!doc) return -1;
    last = doc->total - doc->viewport;
    if (last < 0.0) last = 0.0;
    /* "At the end" is decided from the request, not from where anchoring leaves
     * the viewport: a reader who scrolled to the bottom wants the bottom. */
    doc->pinned_bottom = scroll_y >= last;
    doc->scroll = scroll_y;
    return yamd_lazy_update(doc);
}

int yamd_lazy_set_viewport(yamd_lazy_doc *doc, double viewport_height) {
    if (!doc) return -1;
    doc->viewport = viewport_height > 0.0 ? viewport_height : 0.0;
    return yamd_lazy_update(doc);
}

double yamd_lazy_scroll_y(const yamd_lazy_doc *doc) { return doc ? doc->scroll : 0.0; }

double yamd_lazy_total_height(const yamd_lazy_doc *doc) { return doc ? doc->total : 0.0; }

int yamd_lazy_block_count(const yamd_lazy_doc *doc) { return doc ? doc->count : 0; }

int yamd_lazy_laid_count(const yamd_lazy_doc *doc) { return doc ? doc->laid : 0; }

void yamd_lazy_visible_range(const yamd_lazy_doc *doc, int *lo, int *hi) {
    int from = 0, to = 0;
    if (!doc) {
        if (lo) *lo = 0;
        if (hi) *hi = 0;
        return;
    }
    lazy_range(doc, &from, &to);
    if (lo) *lo = from;
    if (hi) *hi = to;
}

double yamd_lazy_block_top(const yamd_lazy_doc *doc, int index) {
    if (!doc || !doc->tops || index < 0 || index >= doc->count) return 0.0;
    return doc->tops[index];
}

double yamd_lazy_block_height(const yamd_lazy_doc *doc, int index) {
    if (!doc || !doc->advance || index < 0 || index >= doc->count) return 0.0;
    return doc->advance[index];
}

int yamd_lazy_block_measured(const yamd_lazy_doc *doc, int index) {
    if (!doc || !doc->measured || index < 0 || index >= doc->count) return 0;
    return doc->measured[index] ? 1 : 0;
}

const yamd_box *yamd_lazy_block_box(const yamd_lazy_doc *doc, int index) {
    if (!doc || !doc->boxes || index < 0 || index >= doc->count) return NULL;
    return doc->boxes[index];
}
