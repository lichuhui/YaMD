#include "shell/editor_view.h"
#include "core/grapheme.h"
#include "core/utf8.h"

#include <cui/cui.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

void yamd_editor_init(yamd_editor_view *view) {
    memset(view, 0, sizeof *view);
    view->padding = 32.0f;
    view->font_size = 15.0f;
    view->line_height = 1.6f;
    view->content_width = 0;
    view->caret_visible = 1;
}

/* Every line is one step tall: the source does not wrap. That is what lets the
 * visible range be arithmetic on the offset instead of a layout pass over the
 * document (docs/06 §6.5.4 puts wrapping in `layout`, which the reading view
 * uses; the source view keeps `\n` as the only break). */
static float line_step(const yamd_editor_view *view) {
    return view->font_size * view->line_height;
}

/* How far the offset can go before the last line reaches the bottom edge. The
 * trailing `padding` is not counted: scrolled to the end, the last line sits
 * flush with the bottom, which is where a reader expects the document to stop. */
static float max_scroll(const yamd_editor_view *view) {
    float max = view->total_height - view->viewport_h;
    return max > 0.0f ? max : 0.0f;
}

static float clamp_scroll(yamd_editor_view *view, float y) {
    float max = max_scroll(view);
    if (y < 0.0f) return 0.0f;
    return y > max ? max : y;
}

int yamd_editor_scroll_by(yamd_editor_view *view, double dy) {
    float before;
    if (!view) return 0;
    before = view->scroll_y;
    view->scroll_y = clamp_scroll(view, view->scroll_y + (float)dy);
    return view->scroll_y != before;
}

int yamd_editor_scroll_to_offset(yamd_editor_view *view, const yamd_doc *doc, size_t offset) {
    int line = 1, col = 1;
    float target;
    if (!view || !doc) return -1;
    yamd_doc_line_col(doc, offset, &line, &col);
    if (line < 1) line = 1;
    target = (float)(line - 1) * line_step(view);
    view->scroll_y = clamp_scroll(view, target);
    view->fitted = 0;
    return 0;
}

/* The lines the canvas can show, and only those. A 10 MB source is a million
 * lines; measuring every one of them per frame is the frame budget spent on
 * text nobody is looking at (docs/01 NFR-PERF-006). */
static void place_lines(yamd_editor_view *view, cui_ctx *ctx, const yamd_doc *doc, float height) {
    const char *base = yamd_doc_text(doc);
    int count = yamd_doc_line_count(doc);
    float step = line_step(view);
    int first, last, i, n = 0;

    view->total_height = view->padding + (float)count * step;
    view->scroll_y = clamp_scroll(view, view->scroll_y);
    /* One line of slack on each side: a partly visible line is still drawn, and
     * the canvas clips it. Rounding the band exactly is how a blank row appears
     * at a hundredth of a point of offset. */
    first = (int)floorf((view->scroll_y - view->padding) / step) - 1;
    last = (int)ceilf((view->scroll_y + height - view->padding) / step) + 1;
    if (first < 0) first = 0;
    if (last > count) last = count;
    if (last < first) last = first;
    if (last - first > YAMD_EDITOR_MAX_LINES) last = first + YAMD_EDITOR_MAX_LINES;

    for (i = first; i < last; i++) {
        yamd_editor_line *line = &view->lines[n++];
        size_t start = yamd_doc_line_start(doc, i + 1);
        size_t end = (i + 1 < count) ? yamd_doc_line_start(doc, i + 2) : doc->len;
        /* The next line starts after the break; do not draw the break. */
        if (end > start && base[end - 1] == '\n') end--;
        if (end > start && base[end - 1] == '\r') end--;
        line->start = start;
        line->end = end;
        line->x = view->padding;
        line->y = view->padding + (float)i * step - view->scroll_y;
        line->w = cui_measure_text(ctx, CUI_FONT_BODY, view->font_size, base + start,
                                   (int)(end - start)).width;
    }
    view->line_count = n;
    view->first_line = first;
}

/* The caret's position: the line it is on and the width of the text before it.
 * Read from the line index, not from the lines on screen: the caret is often
 * off screen - that is the case the offset has to answer for. */
static void place_caret(yamd_editor_view *view, cui_ctx *ctx, const yamd_doc *doc) {
    const char *base = yamd_doc_text(doc);
    int count = yamd_doc_line_count(doc);
    int line = 1, col = 1;
    size_t start;
    float w = 0.0f;

    yamd_doc_line_col(doc, doc->caret, &line, &col);
    if (line < 1) line = 1;
    /* A document with no lines at all still gets a caret, on the first one. */
    if (count > 0 && line > count) line = count;
    start = yamd_doc_line_start(doc, line);
    if (doc->caret > start)
        w = cui_measure_text(ctx, CUI_FONT_BODY, view->font_size, base + start,
                             (int)(doc->caret - start)).width;
    view->caret_x = view->padding + w;
    view->caret_y = view->padding + (float)(line - 1) * line_step(view) - view->scroll_y;
    view->caret_h = view->font_size * 1.2f;
    view->caret_line = line - 1;
}

/* Follows the caret when it moved, and only then: a wheel notch leaves it where
 * it was, so the reader is not dragged back by a caret that "wants to be seen".
 * Returns 1 when the offset changed and the lines have to be placed again.
 *
 * The caret is parked where a document at rest parks it: a line brought into
 * view keeps the top margin. Scrolling just enough for the caret to be "inside
 * the canvas" parks it on the edge instead - a two-point wide caret against the
 * clip is a dot, and the margin the first line has when the document opens is
 * gone. The margin is only asked for when the viewport can give it: a canvas
 * shorter than margin plus one line has nothing to spare, and then the old rule
 * (do not let the caret above the top) is the best it can do. */
static int fit_caret(yamd_editor_view *view, const yamd_doc *doc) {
    float before = view->scroll_y;
    float step = line_step(view);
    if (view->fitted && view->fitted_caret == doc->caret) return 0;
    view->fitted = 1;
    view->fitted_caret = doc->caret;
    if (view->caret_y < view->padding && view->padding + step <= view->viewport_h)
        view->scroll_y += view->caret_y - view->padding;
    else if (view->caret_y < 0.0f)
        view->scroll_y += view->caret_y;
    else if (view->caret_y + step > view->viewport_h)
        view->scroll_y += view->caret_y + step - view->viewport_h;
    view->scroll_y = clamp_scroll(view, view->scroll_y);
    return view->scroll_y != before;
}

static cui_color text_color(void) { return CUI_COLOR_FOREGROUND; }

/* The selection, under the ink: one rectangle per line for the part of it the
 * selection covers. A line whose break is inside the selection is covered to
 * the end of its text; an empty line like that still gets a space's width, or
 * a reader would not see the newline they are about to delete. */
static void paint_selection(yamd_editor_view *view, yamd_ui *ui, cui_ctx *ctx, const yamd_doc *doc,
                            float origin_x, float origin_y) {
    const char *base = yamd_doc_text(doc);
    size_t a, b;
    int i;
    float step = line_step(view);

    if (!yamd_doc_selection(doc, &a, &b)) return;
    for (i = 0; i < view->line_count; i++) {
        const yamd_editor_line *line = &view->lines[i];
        size_t lo = a > line->start ? a : line->start;
        size_t hi = b < line->end ? b : line->end;
        int break_in = a <= line->start && b > line->end;
        float x0, x1;
        if (line->y + step <= 0.0f || line->y >= view->viewport_h) continue;
        if (lo > hi) continue;
        if (lo == hi && !break_in) continue;
        x0 = origin_x + line->x +
             cui_measure_text(ctx, CUI_FONT_BODY, view->font_size, base + line->start,
                              (int)(lo - line->start)).width;
        x1 = origin_x + line->x +
             cui_measure_text(ctx, CUI_FONT_BODY, view->font_size, base + line->start,
                              (int)(hi - line->start)).width;
        if (x1 <= x0)
            x1 = x0 + cui_measure_text(ctx, CUI_FONT_BODY, view->font_size, " ", 1).width;
        cui_draw_rect(ctx, (cui_rect){ x0, origin_y + line->y, x1 - x0, step },
                      CUI_CORNERS(0.0f), CUI_COLOR_ACCENT_SUBTLE);
        yamd_ui_record_rect(ui, x0, origin_y + line->y, x1 - x0, step);
    }
}

/* FR-WYS-024: where the caret for an arbitrary offset would sit, in the same
 * canvas-local coordinates as view->caret_x/y/h. Nothing is written. */
int yamd_editor_offset_rect(const yamd_editor_view *view, cui_ctx *ctx, const yamd_doc *doc,
                            size_t offset, float *x, float *y, float *h) {
    const char *base;
    int count, line = 1, col = 1;
    size_t start;
    float w = 0.0f;

    if (!view || !ctx || !doc) return -1;
    base = yamd_doc_text(doc);
    count = yamd_doc_line_count(doc);
    yamd_doc_line_col(doc, offset, &line, &col);
    if (line < 1) line = 1;
    if (count > 0 && line > count) line = count;
    start = yamd_doc_line_start(doc, line);
    if (base && offset > start)
        w = cui_measure_text(ctx, CUI_FONT_BODY, view->font_size, base + start,
                             (int)(offset - start)).width;
    if (x) *x = view->padding + w;
    if (y) *y = view->padding + (float)(line - 1) * line_step(view) - view->scroll_y;
    if (h) *h = view->font_size * 1.2f;
    return 0;
}

/* One always-visible extra caret (non-primary multi-cursor or Alt+drag
 * preview), clipped the same way the primary caret is. */
static void paint_extra_caret(yamd_editor_view *view, yamd_ui *ui, cui_ctx *ctx,
                              const yamd_doc *doc, float origin_x, float origin_y,
                              size_t offset) {
    float x = 0.0f, y = 0.0f, h = 0.0f;
    if (yamd_editor_offset_rect(view, ctx, doc, offset, &x, &y, &h) != 0) return;
    if (y < 0.0f || y >= view->viewport_h) return;
    cui_draw_rect(ctx, (cui_rect){ origin_x + x, origin_y + y, 2.0f, h }, CUI_CORNERS(1.0f),
                  CUI_COLOR_FOREGROUND);
    yamd_ui_record_rect(ui, origin_x + x, origin_y + y, 2.0f, h);
}

void yamd_editor_paint(yamd_editor_view *view, yamd_ui *ui, const yamd_doc *doc,
                       float origin_x, float origin_y, float width, float height) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    const char *base = yamd_doc_text(doc);
    int i;

    view->viewport_h = height;
    place_lines(view, ctx, doc, height);
    place_caret(view, ctx, doc);
    if (fit_caret(view, doc)) {
        place_lines(view, ctx, doc, height);
        place_caret(view, ctx, doc);
    }
    (void)width;

    paint_selection(view, ui, ctx, doc, origin_x, origin_y);

    /* CUI hands the canvas its clip rectangle in window coordinates and does
     * not translate the draw calls: without the origin the first padding's
     * worth of lines sits under the menu and tab bars (the first line was
     * clipped away, and clicks hit three lines above what was drawn). */
    for (i = 0; i < view->line_count; i++) {
        const yamd_editor_line *line = &view->lines[i];
        size_t len = line->end - line->start;
        if (len == 0) continue;
        cui_draw_text(ctx, CUI_FONT_BODY, view->font_size,
                      (cui_vec2){ origin_x + line->x, origin_y + line->y }, text_color(),
                      base + line->start, (int)len);
        yamd_ui_record_text(ui, base + line->start, len, origin_x + line->x,
                            origin_y + line->y, view->font_size);
    }

    /* A caret whose line is scrolled above the canvas is not drawn at all. The
     * canvas would clip it to whatever sliver reaches past the edge, and a
     * two-point wide bar sliced down to two points is a dot the reader reads as
     * "the cursor broke". Same rule as the rendered view's overlay: what is off
     * screen is not half-drawn. */
    if (view->caret_visible && view->caret_y >= 0.0f && view->caret_y < view->viewport_h) {
        cui_draw_rect(ctx,
                      (cui_rect){ origin_x + view->caret_x, origin_y + view->caret_y, 2.0f,
                                  view->caret_h },
                      CUI_CORNERS(1.0f), CUI_COLOR_FOREGROUND);
        yamd_ui_record_rect(ui, origin_x + view->caret_x, origin_y + view->caret_y, 2.0f,
                            view->caret_h);
    }

    /* FR-WYS-024: every non-primary cursor is always visible (only the
     * primary blinks), followed by the Alt+drag preview set while dragging. */
    {
        size_t ci;
        for (ci = 1; ci < doc->cursors.count; ci++)
            paint_extra_caret(view, ui, ctx, doc, origin_x, origin_y,
                              doc->cursors.items[ci].caret);
        if (view->preview) {
            for (ci = 0; ci < view->preview->count; ci++)
                paint_extra_caret(view, ui, ctx, doc, origin_x, origin_y,
                                  view->preview->items[ci].caret);
        }
    }
}

int yamd_editor_key(yamd_doc *doc, yamd_ui_key key, int ctrl, int shift, int alt) {
    (void)shift;
    (void)alt;
    if (ctrl) return 0;   /* M0 has no key bindings; Ctrl+B and friends arrive in M4 */
    switch (key) {
    case YAMD_UI_KEY_BACKSPACE:
        return yamd_doc_backspace(doc);
    case YAMD_UI_KEY_DELETE:
        return yamd_doc_delete(doc);
    case YAMD_UI_KEY_LEFT:
        yamd_doc_left(doc);
        return 0;
    case YAMD_UI_KEY_RIGHT:
        yamd_doc_right(doc);
        return 0;
    /* END and HOME are the view's: they mean "the end of this line", and the
     * document alone cannot say which line that is. `yamd_editor_move_to`. */
    case YAMD_UI_KEY_ENTER: {
        static const char nl[] = "\n";
        return yamd_doc_insert(doc, nl, 1);
    }
    default:
        return 0;
    }
}

/* The last byte of a line, without its break: a click past the last character
 * belongs to the line's end, not to the newline after it. */
static size_t line_content_end(const yamd_doc *doc, int line, int count, size_t start) {
    const char *base = yamd_doc_text(doc);
    size_t end = (line < count) ? yamd_doc_line_start(doc, line + 1) : doc->len;
    if (end > start && base[end - 1] == '\n') end--;
    if (end > start && base[end - 1] == '\r') end--;
    return end;
}

/* The byte offset of character column `col` (1-based, as yamd_doc_line_col
 * counts) on `line`. Clamps to the line's end without splitting a character. */
static size_t line_col_offset(const yamd_doc *doc, int line, int count, int col) {
    const char *base = yamd_doc_text(doc);
    size_t start = yamd_doc_line_start(doc, line);
    size_t end = line_content_end(doc, line, count, start);
    size_t at = start;
    int n = 1;
    while (n < col && at < end) {
        size_t next = yamd_grapheme_next(base, end, at);
        if (next <= at) break;
        at = next;
        n++;
    }
    return at;
}

/* FR-WYS-024: the offset of grapheme column `col` (1-based) on a source line. */
size_t yamd_editor_column_offset(const yamd_doc *doc, int line, int col) {
    int count;
    if (!doc) return 0;
    count = yamd_doc_line_count(doc);
    if (count <= 0) return 0;
    if (line < 1) line = 1;
    if (line > count) line = count;
    if (col < 1) col = 1;
    return line_col_offset(doc, line, count, col);
}

int yamd_editor_move_line(yamd_editor_view *view, yamd_doc *doc, int dir) {
    int count, line = 1, col = 1, target;
    size_t at;

    if (!view || !doc || dir == 0) return 0;
    count = yamd_doc_line_count(doc);
    if (count <= 0) return 0;
    yamd_doc_line_col(doc, doc->caret, &line, &col);
    if (!view->goal_valid || view->goal_caret != doc->caret) {
        view->goal_col = col;
        view->goal_caret = doc->caret;
        view->goal_valid = 1;
    }
    target = line + dir;
    /* At either end of the document the caret stays: there is no line to move
     * to, and pretending there is would put it back at the top of the last one. */
    if (target < 1 || target > count) return 0;
    at = line_col_offset(doc, target, count, view->goal_col);
    if (at == doc->caret) return 0;
    doc->caret = doc->anchor = at;
    /* The goal survives: the column the reader wanted, not the one this line
     * could give. */
    view->goal_caret = at;
    return 1;
}

/* HOME and END are the ends of the line the caret is on. They belong to the view
 * and not to `yamd_editor_key`: the document knows its lines, but "this line"
 * is a question only the caret's line number answers, and that is the index the
 * view has already read. */
int yamd_editor_move_to(yamd_editor_view *view, yamd_doc *doc, int to_end) {
    int count, line = 1, col = 1;
    size_t start, at;

    if (!view || !doc) return 0;
    count = yamd_doc_line_count(doc);
    if (count <= 0) return 0;
    yamd_doc_line_col(doc, doc->caret, &line, &col);
    if (line < 1) line = 1;
    if (line > count) line = count;
    start = yamd_doc_line_start(doc, line);
    if (!to_end) {
        /* HOME: the first text of the line, and on a second press the margin
         * itself - the two-step the reader expects from a file with indented
         * lines. A line of nothing but blanks has no first text, so the margin
         * is both steps. */
        const char *base = yamd_doc_text(doc);
        size_t nb = start, end = line_content_end(doc, line, count, start);
        while (nb < end && (base[nb] == ' ' || base[nb] == '\t')) nb++;
        if (nb == end) nb = start;
        at = (doc->caret == nb && nb != start) ? start : nb;
    } else {
        at = line_content_end(doc, line, count, start);
    }
    if (at == doc->caret) return 0;
    doc->caret = doc->anchor = at;
    /* The column is what HOME or END chose, not what the last vertical move
     * was trying to keep. */
    view->goal_valid = 0;
    return 1;
}

/* A page is one screenful less one line: the line at the top of the old view is
 * still at the top of the new one, which is the overlap that lets a reader keep
 * their place. The step is the same `yamd_editor_move_line` the arrows use, so a
 * page keeps the column the arrows keep. */
int yamd_editor_page(yamd_editor_view *view, yamd_doc *doc, int dir) {
    int lines, i, moved = 0;
    float step;

    if (!view || !doc || dir == 0) return 0;
    step = line_step(view);
    if (!(step > 0.0f)) step = 1.0f;
    lines = (int)floorf(view->viewport_h / step) - 1;
    if (lines < 1) lines = 1;
    for (i = 0; i < lines; i++) {
        size_t before = doc->caret;
        (void)yamd_editor_move_line(view, doc, dir);
        if (doc->caret == before) break;
        moved = 1;
    }
    return moved;
}

/* A navigation key that found nowhere to go is still a request to see the caret:
 * pressing Up on the first line after the wheel took the view away must bring
 * the document back to the top, not leave the caret off screen. The follow
 * itself is in `fit_caret`; all this does is forget that it already fitted this
 * caret, so the next frame fits it again. */
void yamd_editor_reveal(yamd_editor_view *view) {
    if (view) view->fitted = 0;
}

int yamd_editor_hit(yamd_editor_view *view, cui_ctx *ctx, const yamd_doc *doc, float x, float y,
                    size_t *offset) {
    const char *base;
    float step, target;
    int count, line;
    size_t start, end, at;
    float prev = 0.0f;

    if (!view || !ctx || !doc || !offset) return -1;
    count = yamd_doc_line_count(doc);
    if (count <= 0) return -1;
    step = line_step(view);
    if (!(step > 0.0f)) return -1;

    /* Which line: the same arithmetic that decides which lines are on screen. */
    line = (int)floorf((y - view->padding + view->scroll_y) / step) + 1;
    if (line < 1) line = 1;
    if (line > count) line = count;
    start = yamd_doc_line_start(doc, line);
    end = line_content_end(doc, line, count, start);
    base = yamd_doc_text(doc);

    /* Which column: the boundary whose measured prefix is nearest the click.
     * Measuring through CUI, not through yamd's own metrics, because CUI is what
     * draws the line - the two must agree or the caret lands where the reader
     * did not click. */
    target = x - view->padding;
    at = start;
    while (at < end) {
        size_t next = yamd_grapheme_next(base, end, at);
        float here;
        if (next <= at) break;
        here = cui_measure_text(ctx, CUI_FONT_BODY, view->font_size, base + start,
                                (int)(next - start)).width;
        if (target < (prev + here) * 0.5f) break;
        prev = here;
        at = next;
    }
    *offset = at;
    return 0;
}

int yamd_editor_text(yamd_doc *doc, const char *utf8, size_t len) {
    return yamd_doc_insert(doc, utf8, len);
}
