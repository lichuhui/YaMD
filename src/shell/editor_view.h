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

#include "core/doc.h"
#include "shell/ui_cui.h"

#define YAMD_EDITOR_MAX_LINES 2048

typedef struct yamd_editor_line {
    size_t start;     /* byte offset of the line's first character */
    size_t end;       /* byte offset one past its last character */
    float x, y, w;    /* where it was drawn, in canvas points */
} yamd_editor_line;

typedef struct yamd_editor_view {
    float padding;        /* left and top margin inside the canvas */
    float font_size;
    float line_height;    /* multiple of font_size, docs/06 TC-LAY-001 */
    float content_width;  /* the column width text is wrapped to */
    float caret_x, caret_y, caret_h;
    int caret_visible;
    yamd_editor_line lines[YAMD_EDITOR_MAX_LINES];
    int line_count;
    float total_height;
} yamd_editor_view;

void yamd_editor_init(yamd_editor_view *view);

/* Lays the document out for a canvas of this size and paints it. Records each
 * drawn line so the interaction tests can assert on the text, not the pixels. */
void yamd_editor_paint(yamd_editor_view *view, yamd_ui *ui, const yamd_doc *doc,
                       float width, float height);

/* Handles one key. Returns true when the key changed the document. */
int yamd_editor_key(yamd_doc *doc, yamd_ui_key key, int ctrl, int shift, int alt);
/* Inserts committed text, as an input method or a paste delivers it. */
int yamd_editor_text(yamd_doc *doc, const char *utf8, size_t len);

#endif /* YAMD_SHELL_EDITOR_VIEW_H */
