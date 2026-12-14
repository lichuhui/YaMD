/* The reading view: a Markdown document painted into the editing canvas
 * (docs/03 §3.2, docs/06 §6.5.4).
 *
 * This is where the three layers built in M3 meet a frame: `layout` turns the
 * document into boxes, `lazy` decides which boxes a viewport needs, `render`
 * paints them onto a canvas, and the adapter hands that canvas to CUI as one
 * picture. Nothing here re-derives a geometry or a colour - every rectangle is
 * a box's, every colour is a theme token - which is what makes "the window shows
 * the document" checkable: the view's pixels must equal what `render` produces
 * for the same scroll offset.
 *
 * **The view owns no text layout of its own.** It owns the index, the scroll
 * offset, the pixel buffer and the picture handle. A document that changed is
 * detected by `yamd_doc`'s revision number, not by comparing buffers: a 10 MB
 * buffer compared every frame is the frame budget spent on "did it change".
 *
 * **A view must be freed before the `yamd_ui` it painted into.** The picture
 * belongs to that context, and CUI textures do not outlive it.
 */
#ifndef YAMD_SHELL_DOC_VIEW_H
#define YAMD_SHELL_DOC_VIEW_H

#include <stddef.h>

#include "core/canvas.h"
#include "core/layout.h"
#include "core/theme.h"
#include "shell/ui_cui.h"

struct yamd_doc;
struct yamd_font_chain;
struct yamd_lazy_doc;
struct yamd_md_document;

typedef struct yamd_doc_view {
    /* The source the boxes were made from, and its parse. */
    char *source;
    size_t source_len;
    unsigned source_revision;
    int have_revision;
    struct yamd_md_document *md;
    struct yamd_lazy_doc *lazy;
    /* Borrowed; the view does not own the chain or the faces in it. */
    const struct yamd_font_chain *fonts;

    yamd_theme theme;
    yamd_layout_options layout; /* width is overwritten on every rebuild */

    /* The pixels, and the picture the adapter holds them in. */
    yamd_canvas canvas;
    yamd_ui_image image;
    yamd_ui *image_ui;
    int image_w, image_h;

    double requested_scroll; /* what the user asked for, before clamping */
    double scroll_y;         /* what is in effect */
    double viewport;
    double content_width;
    double total_height;
    double width, height;    /* the canvas rect, in points */
    int have_index;

    /* What the last paint did, for the tests and the report. */
    int frames;
    int blocks;
    int laid;
} yamd_doc_view;

void yamd_doc_view_init(yamd_doc_view *view);
void yamd_doc_view_free(yamd_doc_view *view);

/* Replaces the source. Parses now; the index is built on the first paint,
 * because its width is the canvas's width and that is not known yet. Keeps the
 * scroll offset at 0: a different document is a different place. */
int yamd_doc_view_set_source(yamd_doc_view *view, const char *markdown, size_t len);

/* Re-reads the document only when its revision changed, keeping the scroll
 * offset. This is what a frame calls. */
int yamd_doc_view_sync(yamd_doc_view *view, const struct yamd_doc *doc);

/* The faces the document is measured and drawn with. Borrowed. NULL draws the
 * surfaces and the lines but no glyphs, which is what a machine without a font
 * file gets instead of a crash. */
void yamd_doc_view_set_fonts(yamd_doc_view *view, const struct yamd_font_chain *fonts);
void yamd_doc_view_set_theme(yamd_doc_view *view, yamd_theme_kind kind);

/* Paints the document into the rectangle (x, y, w, h) of points and returns 0,
 * or -1 when the view or the adapter is missing or the rectangle is empty. */
int yamd_doc_view_paint(yamd_doc_view *view, yamd_ui *ui, float x, float y, float w, float h);

/* Scrolls by `dy` points (positive is down), clamped to the document. */
int yamd_doc_view_scroll_by(yamd_doc_view *view, double dy);
int yamd_doc_view_scroll_to(yamd_doc_view *view, double y);

double yamd_doc_view_scroll_y(const yamd_doc_view *view);
double yamd_doc_view_total_height(const yamd_doc_view *view);
int yamd_doc_view_block_count(const yamd_doc_view *view);
/* How many blocks hold a box after the last paint - the lazy index's number. */
int yamd_doc_view_laid_count(const yamd_doc_view *view);
/* A block's top in document points, or 0 out of range. The pixel tests use it
 * to prove the index and the boxes agree about where a block is. */
double yamd_doc_view_block_top(const yamd_doc_view *view, int index);
/* The pixels of the last paint, for the tests. NULL before the first one. */
const yamd_canvas *yamd_doc_view_canvas(const yamd_doc_view *view);

#endif /* YAMD_SHELL_DOC_VIEW_H */
