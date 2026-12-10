#include "shell/editor_view.h"
#include "core/utf8.h"

#include <cui/cui.h>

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

/* One line of text: where it starts, where it ends, and how wide it is. The
 * M0 canvas does not wrap — the break opportunity rules and the line index
 * arrive with `layout` in M3 (docs/06 §6.5.4) — so a line ends at a newline
 * or at the buffer's end. */
static void build_lines(yamd_editor_view *view, cui_ctx *ctx, const yamd_doc *doc) {
    size_t i = 0, start = 0;
    view->line_count = 0;
    while (i <= doc->len) {
        if (i == doc->len || doc->buf[i] == '\n' || view->line_count == YAMD_EDITOR_MAX_LINES - 1) {
            yamd_editor_line *line = &view->lines[view->line_count++];
            line->start = start;
            line->end = i;
            line->w = cui_measure_text(ctx, CUI_FONT_BODY, view->font_size, doc->buf + start, (int)(i - start)).width;
            start = i + 1;
            if (i == doc->len) break;
        }
        i++;
    }
    view->total_height = view->padding + (float)view->line_count * view->font_size * view->line_height;
}

static void place_lines(yamd_editor_view *view) {
    int i;
    float y = view->padding;
    for (i = 0; i < view->line_count; i++) {
        view->lines[i].x = view->padding;
        view->lines[i].y = y;
        y += view->font_size * view->line_height;
    }
}

/* The caret's position: the line it is on, and the width of the text before
 * it. Measuring that prefix is all M0 needs; hit testing in both directions
 * arrives with the display model (docs/04 §4.4.4). */
static void place_caret(yamd_editor_view *view, cui_ctx *ctx, const yamd_doc *doc) {
    int i;
    for (i = 0; i < view->line_count; i++) {
        const yamd_editor_line *line = &view->lines[i];
        if (doc->caret >= line->start && doc->caret <= line->end) {
            float w = cui_measure_text(ctx, CUI_FONT_BODY, view->font_size, doc->buf + line->start,
                                       (int)(doc->caret - line->start)).width;
            view->caret_x = line->x + w;
            view->caret_y = line->y;
            view->caret_h = view->font_size * 1.2f;
            return;
        }
    }
    view->caret_x = view->padding;
    view->caret_y = view->padding;
    view->caret_h = view->font_size * 1.2f;
}

static cui_color text_color(void) { return CUI_COLOR_FOREGROUND; }

void yamd_editor_paint(yamd_editor_view *view, yamd_ui *ui, const yamd_doc *doc,
                       float width, float height) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    int i;

    build_lines(view, ctx, doc);
    place_lines(view);
    place_caret(view, ctx, doc);
    (void)width;
    (void)height;

    for (i = 0; i < view->line_count; i++) {
        const yamd_editor_line *line = &view->lines[i];
        size_t len = line->end - line->start;
        if (len == 0) continue;
        cui_draw_text(ctx, CUI_FONT_BODY, view->font_size, (cui_vec2){ line->x, line->y },
                      text_color(), doc->buf + line->start, (int)len);
        yamd_ui_record_text(ui, doc->buf + line->start, len, line->x, line->y, view->font_size);
    }

    if (view->caret_visible) {
        cui_draw_rect(ctx, (cui_rect){ view->caret_x, view->caret_y, 2.0f, view->caret_h },
                      CUI_CORNERS(1.0f), CUI_COLOR_FOREGROUND);
    }
}

int yamd_editor_key(yamd_doc *doc, yamd_ui_key key, int ctrl, int shift, int alt) {
    (void)shift;
    (void)alt;
    if (ctrl) return 0;   /* M0 has no key bindings; Ctrl+B and friends arrive in M4 */
    switch (key) {
    case YAMD_UI_KEY_BACKSPACE:
        return yamd_doc_backspace(doc);
    case YAMD_UI_KEY_LEFT:
        yamd_doc_left(doc);
        return 0;
    case YAMD_UI_KEY_END:
        yamd_doc_to_end(doc);
        return 0;
    case YAMD_UI_KEY_ENTER: {
        static const char nl[] = "\n";
        return yamd_doc_insert(doc, nl, 1);
    }
    default:
        return 0;
    }
}

int yamd_editor_text(yamd_doc *doc, const char *utf8, size_t len) {
    return yamd_doc_insert(doc, utf8, len);
}
