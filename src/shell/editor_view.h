/* The editing canvas: paints the document, places the caret, and turns input
 * into model edits (docs/03 §3.2, docs/04 §4.3).
 *
 * M0 shows plain text with a caret — no Markdown styling, no atoms, no
 * selection drawing; those arrive with the display model in M4. What it does
 * establish now is the shape the later milestones keep: a layout pass that
 * turns the buffer into lines with positions, a paint pass that issues draw
 * calls through the adapter, and keyboard handling that edits the document
 * and nothing else.
 */
#ifndef YAMD_SHELL_EDITOR_VIEW_H
#define YAMD_SHELL_EDITOR_VIEW_H

#include "core/caret_set.h"
#include "core/doc.h"
#include "shell/ui_cui.h"

/* How many lines can be on screen at once, not how many the document may have:
 * `lines[]` holds the windowful. 2048 rows of 24 points is a canvas of 49,000
 * points, far past any display. */
#define YAMD_EDITOR_MAX_LINES 2048

typedef struct yamd_editor_line {
    size_t start;     /* byte offset of the line's first character */
    size_t end;       /* byte offset one past its last character */
    float x, y, w;    /* where it was drawn, in canvas points (y includes the scroll) */
} yamd_editor_line;

typedef struct yamd_editor_view {
    float padding;        /* left and top margin inside the canvas */
    float font_size;
    float line_height;    /* multiple of font_size, docs/06 TC-LAY-001 */
    float content_width;  /* the column width text is wrapped to */
    float caret_x, caret_y, caret_h;
    int caret_visible;
    /* The offset is the canvas's, not the widget layer's (docs/03 §3.2): the
     * top of the canvas sits this many points into the content, so 0 shows the
     * first line at `padding`. Every line is the same height here - the source
     * does not wrap - which is what makes "which lines are on screen" arithmetic
     * instead of a layout. */
    float scroll_y;
    float total_height;   /* padding plus every line, drawn or not */
    float viewport_h;     /* the height the offset was last clamped against */
    /* The caret the offset was last fitted to. Scrolling does not move the
     * caret, so a wheel notch is never undone by the caret following itself. */
    size_t fitted_caret;
    int fitted;
    int caret_line;       /* 0-based document line the caret is on */
    /* The lines on screen, not the lines in the file: a frame's cost follows
     * the canvas, not the document. `lines[0]` is document line `first_line`. */
    yamd_editor_line lines[YAMD_EDITOR_MAX_LINES];
    int line_count;
    int first_line;
    /* The column the reader is trying to stay in while moving up and down. A
     * short line clamps the caret to its end, and the next step must not inherit
     * that clamped column: it belongs to a caret the reader did not choose.
     * Invalid as soon as the caret moves any other way, which is what
     * `goal_caret` says - no flag to clear, nothing to forget. */
    int goal_col;
    size_t goal_caret;
    int goal_valid;
    /* FR-WYS-024: Alt+drag preview cursors painted by the next paint, borrowed
     * from the shell while a drag is in progress (NULL otherwise). */
    const yamd_caret_set *preview;
} yamd_editor_view;

void yamd_editor_init(yamd_editor_view *view);

/* Lays out what the canvas shows and paints it. Records each drawn line so the
 * interaction tests can assert on the text, not the pixels. */
void yamd_editor_paint(yamd_editor_view *view, yamd_ui *ui, const yamd_doc *doc,
                       float origin_x, float origin_y, float width, float height);

/* Moves the offset by `dy` points (positive is forward, into the document),
 * clamped to the content. Returns 1 when it moved, 0 at either end. */
int yamd_editor_scroll_by(yamd_editor_view *view, double dy);
/* Scrolls so the line holding `offset` is at the top of the source canvas.
 * Used by outline and search-result jumps in source mode. */
int yamd_editor_scroll_to_offset(yamd_editor_view *view, const yamd_doc *doc, size_t offset);

/* Handles one key. Returns true when the key changed the document. */
int yamd_editor_key(yamd_doc *doc, yamd_ui_key key, int ctrl, int shift, int alt);

/* Moves the caret one line up (`dir` < 0) or down, keeping the column it was in
 * as far as the line it lands on allows. Returns 1 when the caret moved.
 *
 * The source has no wrapping, so "one line" is a line of the file, and the
 * column is the one `yamd_doc_line_col` reports - in characters, not bytes, so
 * a line of Chinese clamps where the reader sees the end. */
int yamd_editor_move_line(yamd_editor_view *view, yamd_doc *doc, int dir);

/* HOME and END: the caret to the start (`to_end` 0) or the end of the line it is
 * on, without the line's break. Returns 1 when it moved.
 *
 * The ends of the *line*, not of the document: Ctrl+Home and Ctrl+End are the
 * document's, and they are the app's to answer (app.c), because they mean the
 * same thing in either view. */
int yamd_editor_move_to(yamd_editor_view *view, yamd_doc *doc, int to_end);

/* A page up (`dir` < 0) or down: one screenful of lines less one, through the
 * same `yamd_editor_move_line` the arrows use, so the column survives and the
 * last screenful is still reachable. Returns 1 when the caret moved. */
int yamd_editor_page(yamd_editor_view *view, yamd_doc *doc, int dir);

/* Asks the next paint to bring the caret back into view even though it did not
 * move - what a navigation key that found nowhere to go still means. The wheel
 * does not do this: scrolling is the reader's own move of the view. */
void yamd_editor_reveal(yamd_editor_view *view);

/* The byte a click at (`x`, `y`) means, in canvas points from the canvas' top
 * left. The source is a grid: which line is arithmetic (see `scroll_y`), and
 * the column is the boundary whose measured prefix is nearest the click - the
 * same `cui_measure_text` the caret is placed with, so what the reader clicks
 * and where the caret lands agree.
 *
 * Returns 0 with *offset filled, or -1 when there is nothing to hit. */
int yamd_editor_hit(yamd_editor_view *view, cui_ctx *ctx, const yamd_doc *doc, float x, float y,
                    size_t *offset);
/* Inserts committed text, as an input method or a paste delivers it. */
int yamd_editor_text(yamd_doc *doc, const char *utf8, size_t len);

/* FR-WYS-024: the byte offset of character column `col_1based` (the column
 * yamd_doc_line_col counts) on a 1-based source line, stepping graphemes from
 * the line start and stopping at the content end before the line break. Short
 * lines clamp to their content end; never splits a cluster or crosses the
 * break. Returns the line's start offset for a NULL document or col < 1. */
size_t yamd_editor_column_offset(const yamd_doc *doc, int line_1based, int col_1based);

/* FR-WYS-024: where the caret for `offset` would be painted, in the same
 * canvas-local coordinates as view->caret_x/y/h (y already has the scroll
 * subtracted, h = font_size * 1.2). Read-only: nothing in the view changes.
 * Returns 0 on success, -1 for bad arguments. */
int yamd_editor_offset_rect(const yamd_editor_view *view, cui_ctx *ctx, const yamd_doc *doc,
                            size_t offset, float *x, float *y, float *h);

#endif /* YAMD_SHELL_EDITOR_VIEW_H */
