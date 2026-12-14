#include "shell/doc_view.h"

#include "core/doc.h"
#include "core/glyph_cache.h"
#include "core/lazy.h"
#include "core/md.h"
#include "core/render.h"
#include "support/clock.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The page margin inside the canvas, on both sides. The document's own width is
 * the canvas width minus twice this; a reading view with no margin would put
 * the text against the window frame and every code block against the edge. */
#define DOC_VIEW_PADDING 24.0
/* Below this the column would be nonsense (a very narrow window); the content
 * keeps this width and overflows the rect rather than collapsing. */
#define DOC_VIEW_MIN_CONTENT 48.0

void yamd_doc_view_init(yamd_doc_view *view) {
    memset(view, 0, sizeof *view);
    yamd_layout_options_init(&view->layout);
    yamd_theme_init(&view->theme, YAMD_THEME_LIGHT);
    view->image = YAMD_UI_IMAGE_NONE;
}

void yamd_doc_view_free(yamd_doc_view *view) {
    if (!view) return;
    if (view->image != YAMD_UI_IMAGE_NONE && view->image_ui)
        yamd_ui_image_destroy(view->image_ui, view->image);
    yamd_glyph_cache_free(view->glyphs);
    yamd_canvas_free(&view->canvas);
    yamd_lazy_free(view->lazy);
    yamd_md_free(view->md);
    free(view->source);
    memset(view, 0, sizeof *view);
    view->image = YAMD_UI_IMAGE_NONE;
}

/* `keep_copy` is the difference between the two callers: a caller that hands
 * over a string of its own may drop it the moment this returns, while the shell
 * hands over the document's own buffer - stable between edits, and the parse
 * copies out of it anyway. The second case does not keep a second copy: on the
 * 10 MB document that is another 10 MB allocation held for as long as the view
 * lives (TC-LAY-014).
 *
 * Without a copy, `source` is NULL and the "is it the same text?" check below
 * is skipped: the shell's caller tracks the document's revision instead, and a
 * NULL source is exactly "no copy to compare against". */
static int doc_view_parse(yamd_doc_view *view, const char *markdown, size_t len, int keep_copy) {
    yamd_md_options md_options;
    yamd_md_document *md;
    char *copy = NULL;

    if (!markdown) {
        markdown = "";
        len = 0;
    }
    if (view->source && view->source_len == len && memcmp(view->source, markdown, len) == 0)
        return 0;
    if (keep_copy) {
        copy = (char *)malloc(len + 1);
        if (!copy) return -1;
        memcpy(copy, markdown, len);
        copy[len] = '\0';
    }
    yamd_md_options_typora(&md_options);
    /* Blocks now, their inlines when a box needs them: on the 10 MB document
     * the inlines are two thirds of a parse and all but a hundredth of them are
     * for paragraphs nobody has looked at (TC-LAY-014). */
    md_options.defer_inlines = 1;
    {
        double t0 = yamd_clock_system();
        md = yamd_md_parse(copy ? copy : markdown, len, &md_options);
        view->parse_ms = (yamd_clock_system() - t0) * 1000.0;
    }
    if (!md) {
        free(copy);
        return -1;
    }
    /* The old tree points into the old buffer: free it before the buffer. */
    yamd_md_free(view->md);
    free(view->source);
    view->source = copy;
    view->source_len = len;
    view->md = md;
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
    view->requested_scroll = 0.0;
    view->scroll_y = 0.0;
    view->total_height = 0.0;
    view->blocks = 0;
    view->laid = 0;
    return 0;
}

int yamd_doc_view_set_source(yamd_doc_view *view, const char *markdown, size_t len) {
    if (!view) return -1;
    return doc_view_parse(view, markdown, len, 1);
}

int yamd_doc_view_sync(yamd_doc_view *view, const struct yamd_doc *doc) {
    double keep;
    int rc;

    if (!view || !doc) return -1;
    if (view->have_revision && view->source_revision == doc->revision) return 0;
    /* An edit keeps the reader where they were: the scroll offset belongs to
     * the person, not to the text. */
    keep = view->requested_scroll;
    rc = doc_view_parse(view, yamd_doc_text(doc), doc->len, 0);
    view->source_revision = doc->revision;
    view->have_revision = 1;
    view->requested_scroll = keep;
    return rc;
}

void yamd_doc_view_set_fonts(yamd_doc_view *view, const struct yamd_font_chain *fonts) {
    if (!view || view->fonts == fonts) return;
    view->fonts = fonts;
    view->layout.fonts = fonts;
    /* Every measurement is a measurement *with these faces*: the index has to go. */
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
}

void yamd_doc_view_set_theme(yamd_doc_view *view, yamd_theme_kind kind) {
    if (!view) return;
    yamd_theme_init(&view->theme, kind);
}

double yamd_doc_view_scroll_y(const yamd_doc_view *view) {
    return view ? view->scroll_y : 0.0;
}

double yamd_doc_view_total_height(const yamd_doc_view *view) {
    return view ? view->total_height : 0.0;
}

int yamd_doc_view_block_count(const yamd_doc_view *view) { return view ? view->blocks : 0; }

int yamd_doc_view_laid_count(const yamd_doc_view *view) { return view ? view->laid : 0; }

double yamd_doc_view_block_top(const yamd_doc_view *view, int index) {
    if (!view || !view->lazy || index < 0) return 0.0;
    return yamd_lazy_block_top(view->lazy, index);
}

const yamd_canvas *yamd_doc_view_canvas(const yamd_doc_view *view) {
    if (!view || !view->canvas.pixels) return NULL;
    return &view->canvas;
}

double yamd_doc_view_parse_ms(const yamd_doc_view *view) { return view ? view->parse_ms : 0.0; }

double yamd_doc_view_index_ms(const yamd_doc_view *view) { return view ? view->index_ms : 0.0; }

int yamd_doc_view_visited(const yamd_doc_view *view) {
    return view ? view->visited : 0;
}

int yamd_doc_view_glyph_misses(const yamd_doc_view *view) {
    if (!view) return 0;
    return yamd_glyph_cache_misses(view->glyphs);
}

/* Builds the index for the current source at this content width. The width is
 * part of the key because a paragraph wraps differently at another width, and
 * every measured height would be a lie. */
static int doc_view_build_index(yamd_doc_view *view, double content, double viewport) {
    yamd_layout_options options = view->layout;
    yamd_lazy_doc *lazy;

    if (!view->md) return -1;
    options.width = content;
    {
        double t0 = yamd_clock_system();
        lazy = yamd_lazy_new(view->md, &options, viewport);
        view->index_ms = (yamd_clock_system() - t0) * 1000.0;
    }
    if (!lazy) return -1;
    yamd_lazy_free(view->lazy);
    view->lazy = lazy;
    view->content_width = content;
    view->viewport = viewport;
    view->have_index = 1;
    return 0;
}

/* The numbers a caller may read between paints. Scrolling can measure blocks
 * and therefore change the document height, so the stats cannot wait for the
 * next paint to be true. */
static void doc_view_stats(yamd_doc_view *view) {
    if (!view->lazy) return;
    view->scroll_y = yamd_lazy_scroll_y(view->lazy);
    view->total_height = yamd_lazy_total_height(view->lazy);
    view->blocks = yamd_lazy_block_count(view->lazy);
    view->laid = yamd_lazy_laid_count(view->lazy);
}

int yamd_doc_view_scroll_to(yamd_doc_view *view, double y) {
    if (!view) return -1;
    view->requested_scroll = y;
    if (view->lazy) {
        if (yamd_lazy_scroll(view->lazy, y) != 0) return -1;
        doc_view_stats(view);
        /* Clamping is the index's answer, not a suggestion: keep the number it
         * settled on, so scrolling up at the top does not bank an offset. */
        view->requested_scroll = view->scroll_y;
    }
    return 0;
}

int yamd_doc_view_scroll_by(yamd_doc_view *view, double dy) {
    if (!view) return -1;
    return yamd_doc_view_scroll_to(view, view->requested_scroll + dy);
}

int yamd_doc_view_paint(yamd_doc_view *view, yamd_ui *ui, float x, float y, float w, float h) {
    yamd_render_options ropts;
    double scale, content;
    int pw, ph, i, first = 0, last = 0;

    if (!view || !ui) return -1;
    if (!(w > 0.0f) || !(h > 0.0f)) return -1;
    view->frames++;
    view->width = w;
    view->height = h;
    scale = (double)yamd_ui_scale(ui);
    if (!(scale > 0.0)) scale = 1.0;

    content = (double)w - 2.0 * DOC_VIEW_PADDING;
    if (content < DOC_VIEW_MIN_CONTENT) content = DOC_VIEW_MIN_CONTENT;
    if (!view->have_index || content != view->content_width) {
        if (doc_view_build_index(view, content, (double)h) != 0) return -1;
    } else if ((double)h != view->viewport) {
        if (yamd_lazy_set_viewport(view->lazy, (double)h) != 0) return -1;
        view->viewport = (double)h;
    }

    /* Scroll first: the index decides where the reader actually is, and the
     * number it returns is the only one the pixels may use. */
    if (yamd_lazy_scroll(view->lazy, view->requested_scroll) != 0) return -1;
    doc_view_stats(view);
    view->requested_scroll = view->scroll_y;

    pw = (int)floor((double)w * scale + 0.5);
    ph = (int)floor((double)h * scale + 0.5);
    if (pw <= 0 || ph <= 0) return -1;
    if (view->canvas.width != pw || view->canvas.height != ph) {
        if (view->image != YAMD_UI_IMAGE_NONE && view->image_ui) {
            yamd_ui_image_destroy(view->image_ui, view->image);
            view->image = YAMD_UI_IMAGE_NONE;
        }
        yamd_canvas_free(&view->canvas);
        if (yamd_canvas_init(&view->canvas, pw, ph) != 0) return -1;
    }
    if (yamd_render_fill_page(&view->theme, &view->canvas) != 0) return -1;

    yamd_render_options_init(&ropts);
    ropts.scale = scale;
    ropts.width = content;
    ropts.origin_y = view->scroll_y;
    ropts.viewport = (double)h;
    /* Created on the first paint, not in init: a view that is never painted
     * (a window that closed, a test that only reads boxes) pays nothing. */
    if (!view->glyphs) view->glyphs = yamd_glyph_cache_new(0);
    ropts.glyph_cache = view->glyphs;
    /* Only the range that holds boxes: asking every block of a 10 MB document
     * whether it has one is 118,000 calls to paint 39 blocks (TC-LAY-013). */
    yamd_lazy_visible_range(view->lazy, &first, &last);
    view->visited = 0;
    for (i = first; i < last; i++) {
        view->visited++;
        const yamd_box *box = yamd_lazy_block_box(view->lazy, i);
        if (!box) continue;
        /* The block's top is in document space and `origin_y` is the scroll
         * offset: render subtracts one from the other, which is the same
         * arithmetic the visibility test uses. */
        if (yamd_render_block(&view->theme, box, DOC_VIEW_PADDING, yamd_lazy_block_top(view->lazy, i),
                              view->fonts, &ropts, &view->canvas) != 0) {
            return -1;
        }
    }

    if (view->image != YAMD_UI_IMAGE_NONE && view->image_ui != ui) {
        /* The old context is gone (or a different one is painting): the handle
         * means nothing here. Dropping it leaks nothing in this process - the
         * context's destruction took its textures with it. */
        view->image = YAMD_UI_IMAGE_NONE;
    }
    if (view->image == YAMD_UI_IMAGE_NONE || view->image_w != pw || view->image_h != ph) {
        view->image = yamd_ui_image_create(ui, pw, ph, view->canvas.pixels);
        view->image_ui = ui;
        view->image_w = pw;
        view->image_h = ph;
        if (view->image == YAMD_UI_IMAGE_NONE) return -1;
    } else {
        yamd_ui_image_update(ui, view->image, pw, ph, view->canvas.pixels);
    }
    yamd_ui_image_paint(ui, view->image, x, y, w, h);
    return 0;
}
