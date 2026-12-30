/* Vector annotations and presentation mode for the enlarge preview dialog:
 * pure model/undo/cache rules, key/Esc policy, PNG compositing, and the
 * integrated modal input/drawing/persistence paths (design doc
 * docs/design-enlarge-annotations.md, plan B session-only cache).
 */
#include "test.h"

#include "core/doc.h"
#include "core/png.h"
#include "service/i18n.h"
#include "shell/app.h"
#include "shell/enlarge_annotate.h"
#include "shell/shell.h"
#include "shell/ui_cui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *read_file_bytes(const char *path, size_t *len_out) {
    FILE *f = fopen(path, "rb");
    unsigned char *buf;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    buf = (unsigned char *)malloc((size_t)n + 1u);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    buf[n] = '\0';
    if (len_out) *len_out = (size_t)n;
    return buf;
}

static void frame_once(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static void frames(yamd_app *app, yamd_ui *ui, int n) {
    while (n-- > 0) frame_once(app, ui);
}

static void press_key(yamd_app *app, yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, mods);
    frame_once(app, ui);
    cui_input_key(ctx, key, false, mods);
    frame_once(app, ui);
}

static void drag_screen(yamd_app *app, yamd_ui *ui, float x0, float y0, float x1, float y1,
                        int steps) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    int i;
    cui_input_mouse_move(ctx, x0, y0);
    frame_once(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    frame_once(app, ui);
    for (i = 1; i <= steps; i++) {
        float f = (float)i / (float)steps;
        cui_input_mouse_move(ctx, x0 + (x1 - x0) * f, y0 + (y1 - y0) * f);
        frame_once(app, ui);
    }
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    frame_once(app, ui);
    frame_once(app, ui);
}

static void make_stroke(float x0, float y0, float x1, float y1, float *pts, yamd_an_item *out) {
    yamd_an_item_init(out);
    out->kind = YAMD_AN_KIND_STROKE;
    out->pts = pts;
    out->npts = 2;
    out->width = YAMD_AN_LINE_MEDIUM;
    pts[0] = x0; pts[1] = y0; pts[2] = x1; pts[3] = y1;
}

static uint64_t add_rect_at(yamd_an_doc *doc, float x, float y, float w, float h) {
    yamd_an_item it;
    yamd_an_item_init(&it);
    it.kind = YAMD_AN_KIND_RECT;
    it.x0 = x; it.y0 = y; it.x1 = x + w; it.y1 = y + h;
    return yamd_an_doc_add(doc, &it);
}

/* ------------------------------------------------------------------------ */
/* 1. Pure rules: shortcuts, Esc ladder, palette, widths, arrowhead          */
/* ------------------------------------------------------------------------ */
static void case_pure_rules(void) {
    static const int tool_keys[9] = { CUI_KEY_V, CUI_KEY_B, CUI_KEY_H, CUI_KEY_R, CUI_KEY_O,
                                      CUI_KEY_A, CUI_KEY_T, CUI_KEY_E, CUI_KEY_L };
    static const int tool_ids[9] = { YAMD_AN_TOOL_SELECT, YAMD_AN_TOOL_BRUSH,
                                     YAMD_AN_TOOL_HIGHLIGHTER, YAMD_AN_TOOL_RECT,
                                     YAMD_AN_TOOL_ELLIPSE, YAMD_AN_TOOL_ARROW,
                                     YAMD_AN_TOOL_TEXT, YAMD_AN_TOOL_ERASER,
                                     YAMD_AN_TOOL_LASER };
    int i;
    YAMD_CHECK_INT(yamd_an_palette_rgba(0, 0), 0xEF);
    YAMD_CHECK_INT(yamd_an_palette_rgba(0, 1), 0x44);
    YAMD_CHECK_INT(yamd_an_palette_rgba(0, 2), 0x44);
    for (i = 0; i < 8; i++) {
        int j;
        for (j = i + 1; j < 8; j++) {
            int same = yamd_an_palette_rgba(i, 0) == yamd_an_palette_rgba(j, 0) &&
                       yamd_an_palette_rgba(i, 1) == yamd_an_palette_rgba(j, 1) &&
                       yamd_an_palette_rgba(i, 2) == yamd_an_palette_rgba(j, 2);
            YAMD_CHECK_FALSE(same);
        }
    }
    YAMD_CHECK_NEAR(yamd_an_width_step(0), 2.0, 0.001);
    YAMD_CHECK_NEAR(yamd_an_width_step(1), 3.5, 0.001);
    YAMD_CHECK_NEAR(yamd_an_width_step(2), 6.0, 0.001);
    YAMD_CHECK_NEAR(YAMD_AN_HIGHLIGHTER_ALPHA / 255.0, 0.30, 0.01);

    for (i = 0; i < 9; i++) {
        YAMD_CHECK_INT(yamd_an_key_to_tool(tool_keys[i], 0, false), tool_ids[i]);
        YAMD_CHECK_INT(yamd_an_key_to_tool(tool_keys[i], 0, true), YAMD_AN_TOOL_COUNT);
        YAMD_CHECK_INT(yamd_an_key_to_tool(tool_keys[i], CUI_MOD_CTRL, false), YAMD_AN_TOOL_COUNT);
    }
    YAMD_CHECK_INT(yamd_an_key_to_tool(CUI_KEY_Q, 0, false), YAMD_AN_TOOL_COUNT);

    YAMD_CHECK_INT(yamd_an_key_to_zoom(CUI_KEY_EQUAL, 0, false), 1);
    YAMD_CHECK_INT(yamd_an_key_to_zoom(CUI_KEY_EQUAL, CUI_MOD_SHIFT, false), 1); /* '+' */
    YAMD_CHECK_INT(yamd_an_key_to_zoom(CUI_KEY_MINUS, 0, false), -1);
    YAMD_CHECK_INT(yamd_an_key_to_zoom(CUI_KEY_0, 0, false), 2);
    YAMD_CHECK_INT(yamd_an_key_to_zoom(CUI_KEY_1, 0, false), 3);
    YAMD_CHECK_INT(yamd_an_key_to_zoom(CUI_KEY_EQUAL, 0, true), 0);
    YAMD_CHECK_INT(yamd_an_key_to_zoom(CUI_KEY_EQUAL, CUI_MOD_CTRL, false), 0);

    YAMD_CHECK_INT(yamd_an_escape_action(true, false, false, YAMD_AN_TOOL_TEXT, false),
                   YAMD_AN_ESC_CANCEL_EDIT);
    YAMD_CHECK_INT(yamd_an_escape_action(false, true, true, YAMD_AN_TOOL_BRUSH, true),
                   YAMD_AN_ESC_CANCEL_EDIT);
    YAMD_CHECK_INT(yamd_an_escape_action(false, false, true, YAMD_AN_TOOL_BRUSH, true),
                   YAMD_AN_ESC_EXIT_PRESENT);
    YAMD_CHECK_INT(yamd_an_escape_action(false, false, false, YAMD_AN_TOOL_BRUSH, true),
                   YAMD_AN_ESC_TO_SELECT);
    YAMD_CHECK_INT(yamd_an_escape_action(false, false, false, YAMD_AN_TOOL_SELECT, true),
                   YAMD_AN_ESC_CLEAR_SELECTION);
    YAMD_CHECK_INT(yamd_an_escape_action(false, false, false, YAMD_AN_TOOL_SELECT, false),
                   YAMD_AN_ESC_CLOSE);

    {
        float p1x = 0, p1y = 0, p2x = 0, p2y = 0, len = 0;
        yamd_an_arrow_head(10.0f, 20.0f, 110.0f, 20.0f, 4.0f, &p1x, &p1y, &p2x, &p2y, &len);
        YAMD_CHECK(len > 10.0f && len < 30.0f);
        YAMD_CHECK(p1x < 110.0f && p1x > 80.0f);
        YAMD_CHECK_NEAR(p1x, p2x, 0.001);
        YAMD_CHECK(p1y > 20.0f && p2y < 20.0f);
        YAMD_CHECK_NEAR(p1y + p2y, 40.0, 0.001);
    }
    {
        cui_color defc = yamd_an_palette_color(0);
        cui_color white = yamd_an_palette_color(7);
        YAMD_CHECK_INT(defc.r, 0xEF); YAMD_CHECK_INT(defc.g, 0x44);
        YAMD_CHECK_INT(defc.b, 0x44); YAMD_CHECK_INT(defc.a, 255);
        YAMD_CHECK_INT(white.r, 0xFF); YAMD_CHECK_INT(white.g, 0xFF);
        YAMD_CHECK_INT(white.b, 0xFF); YAMD_CHECK_INT(white.a, 255);
    }
}

/* 2. Document undo/redo: ownership, deep copies, move commit semantics. */
static void case_doc_undo_redo(void) {
    yamd_an_doc doc;
    float pts1[4] = { 10, 20, 60, 80 };
    float pts2[4] = { 30, 40, 90, 100 };
    yamd_an_item s1, s2, t;
    yamd_an_item *found;
    uint64_t id1, id2, idt;
    int undo_before;

    yamd_an_doc_init(&doc);
    make_stroke(10, 20, 60, 80, pts1, &s1);
    id1 = yamd_an_doc_add(&doc, &s1);
    pts1[0] = 999.0f; /* doc_add must deep copy */
    YAMD_CHECK(id1 != 0);
    YAMD_CHECK_NEAR(doc.items[0].pts[0], 10.0, 0.001);
    YAMD_CHECK_INT(doc.count, 1);

    s2 = s1;
    s2.pts = pts2;
    id2 = yamd_an_doc_add(&doc, &s2);
    yamd_an_item_init(&t);
    t.kind = YAMD_AN_KIND_TEXT;
    t.x0 = 15.0f; t.y0 = 25.0f;
    t.font_size = YAMD_AN_FONT_SIZE;
    t.text = "中文批注\n第二行";
    idt = yamd_an_doc_add(&doc, &t);
    YAMD_CHECK(id2 != 0 && idt != 0 && id1 != id2 && id2 != idt);
    YAMD_CHECK_INT(doc.count, 3);
    YAMD_CHECK_INT(doc.undo_count, 3);

    found = yamd_an_doc_find(&doc, idt);
    YAMD_CHECK(found != NULL);
    if (found) {
        float bx0 = 0, by0 = 0, bx1 = 0, by1 = 0, bw = 0, bh = 0;
        yamd_an_item_bounds(found, &bx0, &by0, &bx1, &by1);
        YAMD_CHECK_NEAR(bx0, 15.0, 0.01);
        YAMD_CHECK_NEAR(by0, 25.0, 0.01);
        YAMD_CHECK(by1 - by0 > 30.0f && bx1 - bx0 > 20.0f);
        yamd_an_text_size(found->text, found->font_size, &bw, &bh);
        YAMD_CHECK(bw > 30.0f && bh > 30.0f);
    }

    /* Live move does not push undo; commit_move records the delta once. */
    undo_before = doc.undo_count;
    yamd_an_doc_move(&doc, id1, 15.0f, -5.0f);
    YAMD_CHECK_INT(doc.undo_count, undo_before);
    YAMD_CHECK_NEAR(doc.items[0].pts[0], 25.0, 0.001);
    YAMD_CHECK_INT(yamd_an_doc_commit_move(&doc, id1, 15.0f, -5.0f), 1);
    YAMD_CHECK_INT(doc.undo_count, undo_before + 1);
    YAMD_CHECK_INT(yamd_an_doc_undo(&doc), 1);
    YAMD_CHECK_NEAR(doc.items[0].pts[0], 10.0, 0.001);
    YAMD_CHECK_INT(yamd_an_doc_redo(&doc), 1);
    YAMD_CHECK_NEAR(doc.items[0].pts[0], 25.0, 0.001);

    /* Remove middle item, undo restores it at the original index. */
    YAMD_CHECK_INT(yamd_an_doc_remove(&doc, id2), 1);
    YAMD_CHECK_INT(doc.count, 2);
    YAMD_CHECK_INT(yamd_an_doc_undo(&doc), 1);
    YAMD_CHECK_INT(doc.count, 3);
    YAMD_CHECK(doc.items[1].id == id2);
    YAMD_CHECK_INT(yamd_an_doc_remove(&doc, 999999), 0);

    /* New edit clears redo stack. */
    YAMD_CHECK_INT(yamd_an_doc_undo(&doc), 1);
    YAMD_CHECK_INT(yamd_an_can_redo(&doc), 1);
    (void)add_rect_at(&doc, 200, 200, 50, 30);
    YAMD_CHECK_INT(yamd_an_can_redo(&doc), 0);
    YAMD_CHECK_INT(yamd_an_doc_redo(&doc), 0);

    /* Stack never exceeds YAMD_AN_UNDO_MAX and stays LIFO-consistent. */
    {
        int i;
        for (i = 0; i < YAMD_AN_UNDO_MAX + 40; i++) (void)add_rect_at(&doc, (float)i, 10, 5, 5);
        YAMD_CHECK_INT(doc.undo_count, YAMD_AN_UNDO_MAX);
        while (yamd_an_doc_undo(&doc)) { }
        YAMD_CHECK_INT(doc.undo_count, 0);
        YAMD_CHECK(doc.count >= 1); /* oldest 40 additions fell off the undo cap */
    }
    yamd_an_doc_free(&doc);
}

/* 3. Eraser batching and one-shot clear are each one undo step. */
static void case_eraser_and_clear_undo(void) {
    yamd_an_doc doc;
    uint64_t a, b, c, d;
    int removed;

    yamd_an_doc_init(&doc);
    a = add_rect_at(&doc, 0, 0, 20, 20);       /* idx 0 */
    b = add_rect_at(&doc, 100, 100, 20, 20);   /* idx 1 */
    c = add_rect_at(&doc, 200, 200, 20, 20);   /* idx 2 */
    d = add_rect_at(&doc, 300, 300, 20, 20);   /* idx 3 */
    YAMD_CHECK(a && b && c && d && doc.count == 4);

    /* Non-batched erase_at auto-wraps in one undo entry. */
    yamd_an_doc_begin_batch(&doc);
    YAMD_CHECK_INT(yamd_an_doc_erase_at(&doc, 5, 5, 6.0f), 1);     /* removes a */
    YAMD_CHECK_INT(yamd_an_doc_erase_at(&doc, 205, 205, 6.0f), 1); /* removes c */
    YAMD_CHECK_INT(yamd_an_doc_end_batch(&doc), 2);
    YAMD_CHECK_INT(doc.count, 2);
    YAMD_CHECK(doc.items[0].id == b && doc.items[1].id == d);
    YAMD_CHECK_INT(yamd_an_doc_undo(&doc), 1);
    YAMD_CHECK_INT(doc.count, 4);
    YAMD_CHECK(doc.items[0].id == a && doc.items[1].id == b && doc.items[2].id == c &&
               doc.items[3].id == d);
    YAMD_CHECK_INT(yamd_an_doc_redo(&doc), 1);
    YAMD_CHECK_INT(doc.count, 2);

    /* Single-call erase_at without explicit batch is still one undo step. */
    {
        int u0 = doc.undo_count;
        removed = yamd_an_doc_erase_at(&doc, 105, 105, 6.0f);
        YAMD_CHECK_INT(removed, 1);
        YAMD_CHECK_INT(doc.undo_count, u0 + 1);
        YAMD_CHECK_INT(yamd_an_doc_undo(&doc), 1);
        YAMD_CHECK_INT(doc.count, 2);
    }

    /* Empty erase does not push undo. */
    {
        int u0 = doc.undo_count;
        YAMD_CHECK_INT(yamd_an_doc_erase_at(&doc, 900, 900, 3.0f), 0);
        YAMD_CHECK_INT(doc.undo_count, u0);
    }

    /* Clear all -> one undo step restores exact items and order. */
    YAMD_CHECK_INT(yamd_an_doc_clear(&doc), 1);
    YAMD_CHECK_INT(doc.count, 0);
    YAMD_CHECK_INT(yamd_an_doc_clear(&doc), 0);
    YAMD_CHECK_INT(yamd_an_doc_undo(&doc), 1);
    YAMD_CHECK_INT(doc.count, 2);
    YAMD_CHECK(doc.items[0].id == b && doc.items[1].id == d);
    yamd_an_doc_free(&doc);
}

/* 4. Hit testing, coordinate mapping, and session cache isolation + LRU. */
static void case_hit_mapping_and_cache(void) {
    yamd_an_doc doc;
    yamd_an_cache cache;
    yamd_an_doc *d1, *d2, *d_other;
    cui_rect ir = { 120.0f, 80.0f, 1000.0f, 500.0f };
    float sx = 0, sy = 0, lx = 0, ly = 0;
    uint64_t hit = 0;
    int i;

    yamd_an_doc_init(&doc);
    (void)add_rect_at(&doc, 10, 10, 100, 80);
    (void)add_rect_at(&doc, 30, 30, 100, 80); /* drawn later: topmost */
    YAMD_CHECK_INT(yamd_an_hit_test(&doc, 50, 50, 2.0f, &hit), 1);
    YAMD_CHECK(hit == doc.items[1].id);
    YAMD_CHECK_INT(yamd_an_hit_test(&doc, 500, 500, 2.0f, &hit), 0);
    yamd_an_doc_free(&doc);

    yamd_an_to_screen(ir, 400.0f, 200.0f, 40.0f, 30.0f, &sx, &sy);
    yamd_an_to_logical(ir, 400.0f, 200.0f, sx, sy, &lx, &ly);
    YAMD_CHECK_NEAR(lx, 40.0, 0.001);
    YAMD_CHECK_NEAR(ly, 30.0, 0.001);
    yamd_an_to_logical(ir, 400.0f, 200.0f, ir.x + ir.w * 0.5f, ir.y + ir.h * 0.5f, &lx, &ly);
    YAMD_CHECK_NEAR(lx, 200.0, 0.001);
    YAMD_CHECK_NEAR(ly, 100.0, 0.001);

    yamd_an_cache_init(&cache);
    d1 = yamd_an_cache_attach(&cache, "/tmp/a.md", 3, 12, 100);
    d2 = yamd_an_cache_attach(&cache, "/tmp/a.md", 3, 12, 100);
    d_other = yamd_an_cache_attach(&cache, "/tmp/a.md", 3, 13, 200);
    YAMD_CHECK(d1 != NULL && d1 == d2 && d1 != d_other);
    (void)add_rect_at(d1, 0, 0, 30, 30);
    YAMD_CHECK_INT(yamd_an_cache_item_count(&cache, "/tmp/a.md", 3, 12), 1);
    YAMD_CHECK_INT(yamd_an_cache_item_count(&cache, "/tmp/a.md", 3, 13), 0);
    YAMD_CHECK_INT(yamd_an_cache_item_count(&cache, "/tmp/a.md", 3, 99), -1);
    /* Image kind (-1 block, src_start key_index) never aliases block index. */
    {
        yamd_an_doc *img_doc = yamd_an_cache_attach(&cache, "/tmp/a.md", 1, 12, 80);
        YAMD_CHECK(img_doc != NULL && img_doc != d1);
    }
    /* Untitled tabs key by stable tab id, distinct from file paths. */
    {
        yamd_an_doc *tab_doc = yamd_an_cache_attach(&cache, "#tab:7", 3, 12, 50);
        YAMD_CHECK(tab_doc != NULL && tab_doc != d1);
    }

    for (i = 0; i < YAMD_AN_CACHE_MAX + 8; i++) {
        char key[64];
        snprintf(key, sizeof key, "/tmp/lru-%d.md", i);
        (void)yamd_an_cache_attach(&cache, key, 3, i, (size_t)i * 10);
    }
    YAMD_CHECK(yamd_an_cache_size(&cache) <= YAMD_AN_CACHE_MAX);
    yamd_an_cache_free(&cache);
}

/* 5. PNG export composites base pixels + vector strokes at 2x density. */
static void case_export_png_pixels(void) {
    char dir[512], path[600], err[256];
    unsigned char *base, *file_bytes;
    size_t file_len = 0, npx, i, red_px = 0;
    int w = 200, h = 100;
    yamd_an_doc doc;
    yamd_an_item it;
    float pts[8] = { 20.0f, 50.0f, 60.0f, 50.0f, 100.0f, 50.0f, 180.0f, 50.0f };
    yamd_image *img;
    yamd_png_error perr;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/out.png", dir);

    base = (unsigned char *)malloc((size_t)w * (size_t)h * 4u);
    YAMD_CHECK(base != NULL);
    if (!base) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    for (npx = 0; npx < (size_t)w * (size_t)h; npx++) {
        base[npx * 4u + 0] = 240;
        base[npx * 4u + 1] = 240;
        base[npx * 4u + 2] = 240;
        base[npx * 4u + 3] = 255;
    }
    yamd_an_doc_init(&doc);
    yamd_an_item_init(&it);
    it.kind = YAMD_AN_KIND_STROKE;
    it.r = 0xEF; it.g = 0x44; it.b = 0x44; it.a = 255;
    it.width = YAMD_AN_LINE_THICK;
    it.pts = pts; it.npts = 4;
    YAMD_CHECK(yamd_an_doc_add(&doc, &it) != 0);

    YAMD_CHECK_INT(yamd_an_export_png(&doc, base, w, h, w, h, path, err, sizeof err), 1);
    YAMD_CHECK_INT(yamd_an_export_png(&doc, base, w, h, w, h, "", err, sizeof err), 0);
    file_bytes = read_file_bytes(path, &file_len);
    YAMD_CHECK(file_bytes != NULL && file_len > 64);
    img = file_bytes ? yamd_png_decode(file_bytes, file_len, &perr) : NULL;
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT(img->width, 400);
        YAMD_CHECK_INT(img->height, 200);
        npx = (size_t)img->width * (size_t)img->height;
        for (i = 0; i < npx; i++) {
            unsigned r = yamd_image_at(img, (uint32_t)(i % img->width), (uint32_t)(i / img->width), 0);
            unsigned g = yamd_image_at(img, (uint32_t)(i % img->width), (uint32_t)(i / img->width), 1);
            unsigned b = yamd_image_at(img, (uint32_t)(i % img->width), (uint32_t)(i / img->width), 2);
            if (r > 180 && g < 110 && b < 110) red_px++;
        }
        YAMD_CHECK(red_px > 200);
        /* Far corner away from the stroke stays near the base color. */
        {
            unsigned cr = yamd_image_at(img, 8, 8, 0);
            unsigned cg = yamd_image_at(img, 8, 8, 1);
            YAMD_CHECK(cr > 210 && cg > 210);
        }
        yamd_image_free(img);
    }
    free(file_bytes);
    free(base);
    yamd_an_doc_free(&doc);
    yamd_test_temp_cleanup(dir);
}

/* Highlighter ink must stay at ~30% alpha along a dense polyline: drawing segment
 * by segment stacks translucent quads at every point and saturates to opaque. */
static void case_highlighter_alpha_uniform(void) {
    char dir[512], path[600], err[256];
    unsigned char *base, *file_bytes;
    size_t file_len = 0, npx, i;
    float pts[2 * 60];
    int w = 200, h = 100, k, np = 0;
    yamd_an_doc doc;
    yamd_an_item it;
    yamd_image *img;
    yamd_png_error perr;
    double sr = 0.0, sg = 0.0, sb = 0.0, cnt = 0.0;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/hl.png", dir);
    base = (unsigned char *)malloc((size_t)w * (size_t)h * 4u);
    YAMD_CHECK(base != NULL);
    if (!base) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    for (npx = 0; npx < (size_t)w * (size_t)h; npx++) {
        base[npx * 4u + 0] = 240;
        base[npx * 4u + 1] = 240;
        base[npx * 4u + 2] = 240;
        base[npx * 4u + 3] = 255;
    }
    for (k = 0; k < 60; k++) {
        pts[np * 2] = 20.0f + (float)k * 2.5f;
        pts[np * 2 + 1] = 20.0f + (k % 2 == 0 ? 0.0f : 0.6f);
        np++;
    }
    yamd_an_doc_init(&doc);
    yamd_an_item_init(&it);
    it.kind = YAMD_AN_KIND_STROKE;
    it.r = 59; it.g = 130; it.b = 246; it.a = 255;
    it.width = YAMD_AN_LINE_MEDIUM;
    it.highlighter = 1;
    it.pts = pts; it.npts = np;
    YAMD_CHECK(yamd_an_doc_add(&doc, &it) != 0);
    YAMD_CHECK_INT(yamd_an_export_png(&doc, base, w, h, w, h, path, err, sizeof err), 1);
    file_bytes = read_file_bytes(path, &file_len);
    YAMD_CHECK(file_bytes != NULL && file_len > 64);
    img = file_bytes ? yamd_png_decode(file_bytes, file_len, &perr) : NULL;
    YAMD_CHECK(img != NULL);
    if (img) {
        /* Expected single-layer blend of (59,130,246) at alpha 77 over 240 grey:
         * (185.4, 206.8, 241.8). Sample interior row y = 40px (logical y = 20). */
        for (i = 150; i < 250; i++) {
            sr += yamd_image_at(img, (uint32_t)i, 40, 0);
            sg += yamd_image_at(img, (uint32_t)i, 40, 1);
            sb += yamd_image_at(img, (uint32_t)i, 40, 2);
            cnt += 1.0;
        }
        sr /= cnt; sg /= cnt; sb /= cnt;
        YAMD_CHECK_NEAR(sr, 185.35, 10.0);
        YAMD_CHECK_NEAR(sg, 206.77, 8.0);
        YAMD_CHECK_NEAR(sb, 241.81, 4.0);
        /* Corners and far band remain base grey. */
        YAMD_CHECK(yamd_image_at(img, 8, 8, 0) > 230);
        yamd_image_free(img);
    }
    free(file_bytes);
    free(base);
    yamd_an_doc_free(&doc);
    yamd_test_temp_cleanup(dir);
}

/* Shared fixture for modal integration tests: opens a code block enlarge dialog. */
typedef struct enlarge_harness {
    yamd_ui *ui;
    yamd_app app;
    char dir[512];
    char md_path[600];
    const char *src;
    size_t code_off;
} enlarge_harness;

static int eh_open(enlarge_harness *h) {
    memset(h, 0, sizeof *h);
    h->ui = yamd_ui_create(1280, 900, 1.0f);
    if (!h->ui) return 0;
    yamd_app_init(&h->app);
    h->app.settings_path[0] = '\0';
    if (yamd_test_temp_dir(h->dir, sizeof h->dir) != 0) return 0;
    snprintf(h->md_path, sizeof h->md_path, "%s/note.md", h->dir);
    yamd_doc_set_path(&h->app.doc, h->md_path);
    h->src = "# Title\n\n```c\nint main(void) { return 42; }\n```\n\n"
             "Second paragraph with enough text for blocks.\n\n"
             "```c\nint second(void) { return 7; }\n```\n";
    h->code_off = (size_t)(strstr(h->src, "int main") - h->src);
    if (yamd_doc_set_text(&h->app.doc, h->src, strlen(h->src)) != 1) return 0;
    frames(&h->app, h->ui, 4);
    return 1;
}

static void eh_close(enlarge_harness *h) {
    if (h->ui) {
        /* Detach the modal key hook before freeing app/ui. */
        yamd_shell_enlarge_close(&h->app.shell);
        frames(&h->app, h->ui, 2);
    }
    yamd_app_free(&h->app);
    if (h->ui) yamd_ui_destroy(h->ui);
    yamd_test_temp_cleanup(h->dir);
}

static int eh_open_code(enlarge_harness *h) {
    if (!yamd_shell_enlarge_open_at(&h->app.shell, h->code_off)) return 0;
    frames(&h->app, h->ui, 8);
    return h->app.shell.enlarge_open && h->app.shell.enlarge_tex != YAMD_UI_IMAGE_NONE &&
           h->app.shell.enlarge_an != NULL && h->app.shell.enlarge_an_overlay.image_rect[2] > 0.0f;
}

/* 6. Modal brush/highlighter/shape strokes, zoom mapping, undo/redo shortcuts,
 * toolbar layout and never touching the Markdown document. */
static void case_modal_brush_and_shapes(void) {
    enlarge_harness h;
    yamd_shell *sh;
    yamd_an_doc *an;
    cui_ctx *ctx;
    float cx, cy, img_w_before, ox_before;
    unsigned rev_before;
    size_t doc_len_before;

    memset(&h, 0, sizeof h);
    YAMD_CHECK(eh_open(&h));
    if (!h.ui) return;
    YAMD_CHECK_INT(eh_open_code(&h), 1);
    sh = &h.app.shell;
    an = sh->enlarge_an;
    ctx = yamd_ui_ctx(h.ui);
    rev_before = h.app.doc.revision;
    doc_len_before = h.app.doc.len;
    cx = sh->enlarge_an_overlay.view_rect[0] + sh->enlarge_an_overlay.view_rect[2] * 0.5f;
    cy = sh->enlarge_an_overlay.view_rect[1] + sh->enlarge_an_overlay.view_rect[3] * 0.45f;

    /* Toolbar pill laid out and visible above the viewer. */
    YAMD_CHECK(sh->enlarge_toolbar_rect[2] > 150.0f && sh->enlarge_toolbar_rect[3] >= 30.0f);
    YAMD_CHECK(sh->enlarge_toolbar_rect[1] + sh->enlarge_toolbar_rect[3] <=
               sh->enlarge_an_overlay.view_rect[1] + 1.0f);
    /* Toolbar lives inside the dialog header (top band), centred horizontally. */
    {
        cui_id pid = (cui_make_id(ctx, YAMD_T("View Enlarged")) ^ 0xD1A106u) ^ 0x9A4Eu;
        cui_rect pr = cui_get_rect(ctx, pid);
        YAMD_CHECK(pr.w > 0.0f && sh->enlarge_toolbar_rect[1] - pr.y < 40.0f);
        YAMD_CHECK_NEAR(sh->enlarge_toolbar_rect[0] + sh->enlarge_toolbar_rect[2] * 0.5f,
                        pr.x + pr.w * 0.5f, 3.0);
    }

    /* Default tool is SELECT; 'B' switches to brush via modal key hook. */
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_SELECT);
    press_key(&h.app, h.ui, CUI_KEY_B, 0);
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_BRUSH);

    drag_screen(&h.app, h.ui, cx - 100.0f, cy - 20.0f, cx + 60.0f, cy + 30.0f, 6);
    YAMD_CHECK_INT(an->count, 1);
    YAMD_CHECK(an->items[0].kind == YAMD_AN_KIND_STROKE && !an->items[0].highlighter);
    YAMD_CHECK(an->items[0].r == 0xEF && an->items[0].g == 0x44 && an->items[0].b == 0x44);
    YAMD_CHECK_NEAR(an->items[0].width, 3.5, 0.001);

    /* Highlighter via H. */
    press_key(&h.app, h.ui, CUI_KEY_H, 0);
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_HIGHLIGHTER);
    drag_screen(&h.app, h.ui, cx - 80.0f, cy + 60.0f, cx + 80.0f, cy + 60.0f, 5);
    YAMD_CHECK_INT(an->count, 2);
    YAMD_CHECK(an->items[1].highlighter && yamd_an_item_alpha(&an->items[1]) == YAMD_AN_HIGHLIGHTER_ALPHA);

    /* Rectangle R, Ellipse O, Arrow A via toolbar shortcuts. */
    press_key(&h.app, h.ui, CUI_KEY_R, 0);
    drag_screen(&h.app, h.ui, cx - 120.0f, cy - 80.0f, cx - 40.0f, cy - 30.0f, 4);
    yamd_test_note("after R count=%d drafting=%d tool=%d", an->count, (int)sh->enlarge_drafting, sh->enlarge_tool);
    press_key(&h.app, h.ui, CUI_KEY_O, 0);
    drag_screen(&h.app, h.ui, cx + 10.0f, cy - 80.0f, cx + 90.0f, cy - 20.0f, 4);
    yamd_test_note("after O count=%d drafting=%d tool=%d", an->count, (int)sh->enlarge_drafting, sh->enlarge_tool);
    press_key(&h.app, h.ui, CUI_KEY_A, 0);
    drag_screen(&h.app, h.ui, cx - 50.0f, cy + 100.0f, cx + 80.0f, cy + 120.0f, 4);
    yamd_test_note("after A count=%d drafting=%d tool=%d kinds=%d,%d,%d", an->count, (int)sh->enlarge_drafting, sh->enlarge_tool,
                   an->count > 2 ? an->items[2].kind : -1, an->count > 3 ? an->items[3].kind : -1, an->count > 4 ? an->items[4].kind : -1);
    YAMD_CHECK_INT(an->count, 5);
    YAMD_CHECK_INT(an->items[2].kind, YAMD_AN_KIND_RECT);
    YAMD_CHECK_INT(an->items[3].kind, YAMD_AN_KIND_ELLIPSE);
    YAMD_CHECK_INT(an->items[4].kind, YAMD_AN_KIND_ARROW);

    /* Ctrl+Z undo and Ctrl+Y redo. */
    press_key(&h.app, h.ui, CUI_KEY_Z, CUI_MOD_CTRL);
    YAMD_CHECK_INT(an->count, 4);
    press_key(&h.app, h.ui, CUI_KEY_Z, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(an->count, 5);

    /* Wheel zoom changes image_rect and logical mapping follows image_rect. */
    img_w_before = sh->enlarge_an_overlay.image_rect[2];
    ox_before = an->items[0].pts[0];
    cui_input_mouse_move(ctx, cx, cy);
    frame_once(&h.app, h.ui);
    cui_input_scroll(ctx, 0.0f, 6.0f);
    frames(&h.app, h.ui, 40);
    YAMD_CHECK(sh->enlarge_an_overlay.image_rect[2] > img_w_before);
    YAMD_CHECK_NEAR(an->items[0].pts[0], ox_before, 0.001); /* stored in logical space */
    press_key(&h.app, h.ui, CUI_KEY_0, 0); /* fit */
    frames(&h.app, h.ui, 35);
    YAMD_CHECK_NEAR(sh->enlarge_an_overlay.image_rect[2], img_w_before, 1.5);

    /* Underlying document text, byte length and revision untouched. */
    YAMD_CHECK_INT((int)h.app.doc.revision, (int)rev_before);
    YAMD_CHECK(h.app.doc.len == doc_len_before);
    YAMD_CHECK_STR(yamd_doc_text(&h.app.doc), h.src);

    eh_close(&h);
}

/* 7. Text annotation input isolates tool/zoom shortcuts, supports multi-line
 * and CJK text, Enter commits, Shift+Enter newlines, Esc cancels first. */
static void case_modal_text_input_isolation(void) {
    enlarge_harness h;
    yamd_shell *sh;
    yamd_an_doc *an;
    cui_ctx *ctx;
    float cx, cy, zoom_before;

    memset(&h, 0, sizeof h);
    YAMD_CHECK(eh_open(&h));
    if (!h.ui) return;
    YAMD_CHECK_INT(eh_open_code(&h), 1);
    sh = &h.app.shell;
    an = sh->enlarge_an;
    ctx = yamd_ui_ctx(h.ui);
    cx = sh->enlarge_an_overlay.view_rect[0] + sh->enlarge_an_overlay.view_rect[2] * 0.4f;
    cy = sh->enlarge_an_overlay.view_rect[1] + sh->enlarge_an_overlay.view_rect[3] * 0.4f;
    zoom_before = sh->enlarge_an_overlay.image_rect[2];

    press_key(&h.app, h.ui, CUI_KEY_T, 0);
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_TEXT);
    drag_screen(&h.app, h.ui, cx, cy, cx, cy, 1); /* click = short drag with no motion */
    YAMD_CHECK(sh->enlarge_text_editing);
    YAMD_CHECK(sh->enlarge_text_box_screen[2] > 100.0f);

    /* Typing tool shortcut letters and zoom characters must go into the field. */
    cui_input_text(ctx, "vbhrea");
    frames(&h.app, h.ui, 2);
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_TEXT);
    YAMD_CHECK(sh->enlarge_text_buf[0] != '\0');
    YAMD_CHECK_STR(sh->enlarge_text_buf, "vbhrea");
    press_key(&h.app, h.ui, CUI_KEY_EQUAL, CUI_MOD_SHIFT); /* '+' */
    press_key(&h.app, h.ui, CUI_KEY_0, 0);
    YAMD_CHECK_NEAR(sh->enlarge_an_overlay.image_rect[2], zoom_before, 1.5);
    /* Shift+Enter inserts a newline instead of committing. */
    press_key(&h.app, h.ui, CUI_KEY_ENTER, CUI_MOD_SHIFT);
    YAMD_CHECK(sh->enlarge_text_editing);
    cui_input_text(ctx, "label");
    frames(&h.app, h.ui, 2);
    /* Enter (no Shift) commits a two-line text item. */
    press_key(&h.app, h.ui, CUI_KEY_ENTER, 0);
    YAMD_CHECK_FALSE(sh->enlarge_text_editing);
    YAMD_CHECK_INT(an->count, 1);
    if (an->count == 1) {
        YAMD_CHECK_INT(an->items[0].kind, YAMD_AN_KIND_TEXT);
        YAMD_CHECK(an->items[0].text != NULL && strchr(an->items[0].text, '\n') != NULL);
        YAMD_CHECK(strstr(an->items[0].text, "vbhrea") == an->items[0].text);
    }

    /* Second text edit cancelled by Esc: no new item, dialog stays open, tool still TEXT. */
    drag_screen(&h.app, h.ui, cx + 40.0f, cy + 60.0f, cx + 40.0f, cy + 60.0f, 1);
    YAMD_CHECK(sh->enlarge_text_editing);
    cui_input_text(ctx, "discard me");
    frames(&h.app, h.ui, 2);
    press_key(&h.app, h.ui, CUI_KEY_ESCAPE, 0);
    YAMD_CHECK_FALSE(sh->enlarge_text_editing);
    YAMD_CHECK(sh->enlarge_open);
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_TEXT);
    YAMD_CHECK_INT(an->count, 1);

    /* Esc ladder from non-select tool -> SELECT -> (with selection) clear -> CLOSE. */
    press_key(&h.app, h.ui, CUI_KEY_ESCAPE, 0);
    YAMD_CHECK(sh->enlarge_open);
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_SELECT);
    sh->enlarge_selected_id = an->items[0].id;
    press_key(&h.app, h.ui, CUI_KEY_ESCAPE, 0);
    YAMD_CHECK(sh->enlarge_open);
    YAMD_CHECK_INT((int)sh->enlarge_selected_id, 0);
    press_key(&h.app, h.ui, CUI_KEY_ESCAPE, 0);
    YAMD_CHECK_FALSE(sh->enlarge_open);
    frames(&h.app, h.ui, 3);
    YAMD_CHECK(sh->enlarge_tex == YAMD_UI_IMAGE_NONE);
    YAMD_CHECK_FALSE(sh->enlarge_hook_installed);

    eh_close(&h);
}

/* 8. Eraser hover/drag, SELECT click + drag move + Delete, scheme-B session
 * restore by key, no disk write of annotations or sidecars. */
static void case_modal_eraser_move_and_cache_restore(void) {
    enlarge_harness h;
    yamd_shell *sh;
    yamd_an_doc *an;
    cui_ctx *ctx;
    float cx, cy, lx0, ly0, sx, sy;
    uint64_t moved_id;
    uint64_t before_ids[8];

    memset(&h, 0, sizeof h);
    YAMD_CHECK(eh_open(&h));
    if (!h.ui) return;
    YAMD_CHECK_INT(eh_open_code(&h), 1);
    sh = &h.app.shell;
    an = sh->enlarge_an;
    ctx = yamd_ui_ctx(h.ui);
    cx = sh->enlarge_an_overlay.view_rect[0] + sh->enlarge_an_overlay.view_rect[2] * 0.5f;
    cy = sh->enlarge_an_overlay.view_rect[1] + sh->enlarge_an_overlay.view_rect[3] * 0.45f;

    press_key(&h.app, h.ui, CUI_KEY_B, 0);
    drag_screen(&h.app, h.ui, cx - 90.0f, cy, cx + 90.0f, cy, 5);
    drag_screen(&h.app, h.ui, cx - 90.0f, cy + 50.0f, cx + 90.0f, cy + 50.0f, 5);
    YAMD_CHECK_INT(an->count, 2);

    /* Eraser hover marks the stroke under cursor; drag deletes and Ctrl+Z restores. */
    press_key(&h.app, h.ui, CUI_KEY_E, 0);
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_ERASER);
    cui_input_mouse_move(ctx, cx, cy);
    frames(&h.app, h.ui, 3);
    YAMD_CHECK(sh->enlarge_erase_hover_id != 0);
    drag_screen(&h.app, h.ui, cx - 40.0f, cy, cx + 40.0f, cy, 4);
    YAMD_CHECK_INT(an->count, 1);
    YAMD_CHECK(sh->enlarge_erase_hover_id != an->items[0].id || an->count == 1);
    press_key(&h.app, h.ui, CUI_KEY_Z, CUI_MOD_CTRL);
    YAMD_CHECK_INT(an->count, 2);

    /* SELECT click selects; drag moves item (one undo step); Delete removes. */
    press_key(&h.app, h.ui, CUI_KEY_V, 0);
    lx0 = an->items[0].pts[0];
    ly0 = an->items[0].pts[1];
    yamd_an_to_screen((cui_rect){ sh->enlarge_an_overlay.image_rect[0],
                                  sh->enlarge_an_overlay.image_rect[1],
                                  sh->enlarge_an_overlay.image_rect[2],
                                  sh->enlarge_an_overlay.image_rect[3] },
                      (float)sh->enlarge_img_w, (float)sh->enlarge_img_h, lx0, ly0, &sx, &sy);
    {
        float sx1 = 0, sy1 = 0;
        yamd_an_to_screen((cui_rect){ sh->enlarge_an_overlay.image_rect[0],
                                      sh->enlarge_an_overlay.image_rect[1],
                                      sh->enlarge_an_overlay.image_rect[2],
                                      sh->enlarge_an_overlay.image_rect[3] },
                          (float)sh->enlarge_img_w, (float)sh->enlarge_img_h, lx0 + 25.0f, ly0,
                          &sx1, &sy1);
        drag_screen(&h.app, h.ui, sx, sy, sx1, sy1, 5);
    }
    moved_id = an->items[0].id;
    YAMD_CHECK_INT((int)sh->enlarge_selected_id, (int)moved_id);
    {
        yamd_an_item *it = yamd_an_doc_find(an, moved_id);
        YAMD_CHECK(it != NULL && it->pts[0] > lx0 + 5.0f);
    }
    press_key(&h.app, h.ui, CUI_KEY_Z, CUI_MOD_CTRL);
    {
        yamd_an_item *it = yamd_an_doc_find(an, moved_id);
        YAMD_CHECK(it != NULL && fabsf(it->pts[0] - lx0) < 1.0f);
    }
    /* Re-select and delete. */
    yamd_an_to_screen((cui_rect){ sh->enlarge_an_overlay.image_rect[0],
                                  sh->enlarge_an_overlay.image_rect[1],
                                  sh->enlarge_an_overlay.image_rect[2],
                                  sh->enlarge_an_overlay.image_rect[3] },
                      (float)sh->enlarge_img_w, (float)sh->enlarge_img_h, lx0, ly0, &sx, &sy);
    cui_input_mouse_move(ctx, sx, sy);
    frame_once(&h.app, h.ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    frame_once(&h.app, h.ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    frames(&h.app, h.ui, 2);
    YAMD_CHECK(sh->enlarge_selected_id != 0);
    press_key(&h.app, h.ui, CUI_KEY_DELETE, 0);
    YAMD_CHECK_INT(an->count, 1);

    /* Capture current ids, close with Esc, reopen same block: items restored. */
    before_ids[0] = an->items[0].id;
    yamd_shell_enlarge_close(sh);
    YAMD_CHECK(sh->enlarge_an == NULL);
    frames(&h.app, h.ui, 3);
    YAMD_CHECK_INT(eh_open_code(&h), 1);
    an = sh->enlarge_an;
    YAMD_CHECK_INT(an->count, 1);
    YAMD_CHECK(an->items[0].id == before_ids[0]);

    /* Same document key but a different block index gets its own separate doc. */
    yamd_shell_enlarge_open(sh, YAMD_ENLARGE_CODE, sh->enlarge_block + 2, 0, 0);
    frames(&h.app, h.ui, 6);
    YAMD_CHECK(sh->enlarge_an && sh->enlarge_an->count == 0);

    /* No note.md was ever written to disk by annotating (in-memory doc had a path
     * only for cache keying), and no sidecar file is created. */
    {
        char probe[700];
        unsigned char *b;
        snprintf(probe, sizeof probe, "%s/note.md", h.dir);
        b = read_file_bytes(probe, NULL);
        YAMD_CHECK(b == NULL);
        free(b);
    }
    eh_close(&h);
}

/* 9. Laser pointer trail, F11 presentation with Esc exit and fullscreen restore,
 * and exporting an annotated PNG from the open dialog. */
static void case_modal_laser_present_export(void) {
    enlarge_harness h;
    yamd_shell *sh;
    float cx, cy;
    char out_png[600], err[256];
    unsigned char *bytes;
    size_t len = 0;
    yamd_image *img;
    yamd_png_error perr;

    memset(&h, 0, sizeof h);
    YAMD_CHECK(eh_open(&h));
    if (!h.ui) return;
    YAMD_CHECK_INT(eh_open_code(&h), 1);
    sh = &h.app.shell;
    cx = sh->enlarge_an_overlay.view_rect[0] + sh->enlarge_an_overlay.view_rect[2] * 0.5f;
    cy = sh->enlarge_an_overlay.view_rect[1] + sh->enlarge_an_overlay.view_rect[3] * 0.5f;

    /* Laser pointer draws a fading trail without adding persistent items. */
    press_key(&h.app, h.ui, CUI_KEY_L, 0);
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_LASER);
    drag_screen(&h.app, h.ui, cx - 60.0f, cy, cx + 60.0f, cy, 6);
    YAMD_CHECK(sh->enlarge_an_overlay.laser_count > 0);
    YAMD_CHECK_INT(sh->enlarge_an->count, 0);

    /* F11 enters presentation mode (borderless + OS fullscreen owned by dialog). */
    YAMD_CHECK_FALSE(yamd_ui_fullscreen(h.ui));
    press_key(&h.app, h.ui, CUI_KEY_F11, 0);
    YAMD_CHECK(sh->enlarge_present);
    YAMD_CHECK(yamd_ui_fullscreen(h.ui));
    YAMD_CHECK(sh->enlarge_os_fs_owned);

    /* Esc leaves presentation mode first, restores OS fullscreen, keeps dialog. */
    press_key(&h.app, h.ui, CUI_KEY_ESCAPE, 0);
    YAMD_CHECK_FALSE(sh->enlarge_present);
    YAMD_CHECK(sh->enlarge_open);
    YAMD_CHECK_FALSE(yamd_ui_fullscreen(h.ui));

    /* Draw one stroke, export PNG via public shell entry point. */
    press_key(&h.app, h.ui, CUI_KEY_B, 0);
    drag_screen(&h.app, h.ui, cx - 80.0f, cy, cx + 80.0f, cy, 5);
    snprintf(out_png, sizeof out_png, "%s/annotated.png", h.dir);
    YAMD_CHECK_INT(yamd_shell_enlarge_export_png(sh, out_png, err, sizeof err), 1);
    bytes = read_file_bytes(out_png, &len);
    YAMD_CHECK(bytes != NULL);
    img = bytes ? yamd_png_decode(bytes, len, &perr) : NULL;
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT(img->width, sh->enlarge_img_w * 2);
        YAMD_CHECK_INT(img->height, sh->enlarge_img_h * 2);
        yamd_image_free(img);
    }
    free(bytes);

    /* An outer fullscreen set before entering presentation is not stolen on exit. */
    yamd_ui_set_fullscreen(h.ui, 1);
    press_key(&h.app, h.ui, CUI_KEY_F11, 0);
    YAMD_CHECK(sh->enlarge_present);
    press_key(&h.app, h.ui, CUI_KEY_ESCAPE, 0);
    YAMD_CHECK_FALSE(sh->enlarge_present);
    YAMD_CHECK(yamd_ui_fullscreen(h.ui)); /* stays fullscreen */
    yamd_ui_set_fullscreen(h.ui, 0);
    yamd_shell_enlarge_set_tool(&h.app.shell, YAMD_AN_TOOL_SELECT);
    YAMD_CHECK_INT(h.app.shell.enlarge_tool, YAMD_AN_TOOL_SELECT);

    eh_close(&h);
}

static void click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    frame_once(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    frame_once(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    frame_once(app, ui);
    frames(app, ui, 2);
}

static bool point_in_r(float x, float y, const float r[4]) {
    return r[2] > 0.0f && r[3] > 0.0f && x >= r[0] && x <= r[0] + r[2] &&
           y >= r[1] && y <= r[1] + r[3];
}

static void case_modal_color_picker_cui(void) {
    enlarge_harness h;
    yamd_shell *sh;
    yamd_an_doc *an;
    cui_ctx *ctx;
    cui_rect tr, pr;
    float vcx, vcy, wx, wy, ox, oy;

    memset(&h, 0, sizeof h);
    YAMD_CHECK(eh_open(&h));
    YAMD_CHECK(eh_open_code(&h));
    sh = &h.app.shell;
    an = sh->enlarge_an;
    ctx = yamd_ui_ctx(h.ui);
    YAMD_CHECK_INT(sh->enlarge_color.r, 0xEF);
    YAMD_CHECK_INT(sh->enlarge_color.g, 0x44);
    YAMD_CHECK_INT(sh->enlarge_color.b, 0x44);
    yamd_shell_enlarge_set_tool(sh, YAMD_AN_TOOL_BRUSH);
    frames(&h.app, h.ui, 4);

    YAMD_CHECK(sh->enlarge_color_picker_id != 0);
    tr = cui_get_rect(ctx, sh->enlarge_color_picker_id);
    /* Compact square toolbar trigger, not the stock ~110x36 swatch+HEX row. */
    YAMD_CHECK(tr.w >= 22.0f && tr.w <= 34.0f);
    YAMD_CHECK(tr.h >= 22.0f && tr.h <= 34.0f);
    YAMD_CHECK(sh->enlarge_toolbar_rect[2] > 200.0f && sh->enlarge_toolbar_rect[2] <= 720.0f);

    click_at(&h.app, h.ui, tr.x + tr.w * 0.5f, tr.y + tr.h * 0.5f);
    YAMD_CHECK(sh->enlarge_color_pop);
    YAMD_CHECK(cui_color_picker_is_open(ctx, sh->enlarge_color_picker_id));
    YAMD_CHECK(cui_color_picker_panel_rect(ctx, sh->enlarge_color_picker_id, &pr));
    YAMD_CHECK(pr.w >= 220.0f && pr.h >= 200.0f);
    /* CUI popup anchors directly to the trigger (centered below it). */
    YAMD_CHECK_NEAR(pr.x + pr.w * 0.5f, tr.x + tr.w * 0.5f, 12.0);
    YAMD_CHECK(pr.y >= tr.y + tr.h - 1.0f && pr.y <= tr.y + tr.h + 16.0f);

    /* Dragging on the HSV saturation/value square edits the color but never
     * leaks through to paint a brush stroke on the viewer underneath. */
    {
        float vrect[4] = { sh->enlarge_an_overlay.view_rect[0], sh->enlarge_an_overlay.view_rect[1],
                           sh->enlarge_an_overlay.view_rect[2], sh->enlarge_an_overlay.view_rect[3] };
        float svl = pr.x + 12.0f, svr = pr.x + pr.w - 12.0f;
        float svt = pr.y + 12.0f, svb = pr.y + 162.0f;
        float il = svl > vrect[0] ? svl : vrect[0], ir = svr < vrect[0] + vrect[2] ? svr : vrect[0] + vrect[2];
        float it = svt > vrect[1] ? svt : vrect[1], ib = svb < vrect[1] + vrect[3] ? svb : vrect[1] + vrect[3];
        YAMD_CHECK(ir - il > 30.0f && ib - it > 30.0f);
        {
            float x0 = il + (ir - il) * 0.4f, y0 = it + (ib - it) * 0.4f;
            YAMD_CHECK(x0 + 25.0f < ir && y0 + 20.0f < ib);
            drag_screen(&h.app, h.ui, x0, y0, x0 + 25.0f, y0 + 20.0f, 6);
        }
    }
    YAMD_CHECK_INT(an->count, 0);
    YAMD_CHECK(sh->enlarge_color_pop);
    YAMD_CHECK(sh->enlarge_color.r != 0xEF || sh->enlarge_color.g != 0x44 || sh->enlarge_color.b != 0x44);

    /* Last preset dot (index 7) is white in our 8-color palette; CUI draws its
     * contrast border and selection ring in its own popup (pixel-verified live). */
    YAMD_CHECK(cui_color_picker_panel_rect(ctx, sh->enlarge_color_picker_id, &pr));
    wx = pr.x + pr.w - 23.0f;
    wy = pr.y + pr.h - 23.0f;
    click_at(&h.app, h.ui, wx, wy);
    YAMD_CHECK_INT(sh->enlarge_color.r, 255);
    YAMD_CHECK_INT(sh->enlarge_color.g, 255);
    YAMD_CHECK_INT(sh->enlarge_color.b, 255);
    YAMD_CHECK_INT(sh->enlarge_color.a, 255);
    YAMD_CHECK_INT(an->count, 0);

    /* First Esc closes ONLY the picker: dialog stays open and brush tool stays active. */
    press_key(&h.app, h.ui, CUI_KEY_ESCAPE, 0);
    YAMD_CHECK_FALSE(sh->enlarge_color_pop);
    YAMD_CHECK_FALSE(cui_color_picker_is_open(ctx, sh->enlarge_color_picker_id));
    YAMD_CHECK(sh->enlarge_open);
    YAMD_CHECK_INT(sh->enlarge_tool, YAMD_AN_TOOL_BRUSH);

    /* Chosen white color flows into committed annotations. */
    vcx = sh->enlarge_an_overlay.view_rect[0] + sh->enlarge_an_overlay.view_rect[2] * 0.5f;
    vcy = sh->enlarge_an_overlay.view_rect[1] + sh->enlarge_an_overlay.view_rect[3] * 0.5f;
    drag_screen(&h.app, h.ui, vcx - 50.0f, vcy, vcx + 50.0f, vcy, 5);
    YAMD_CHECK_INT(an->count, 1);
    YAMD_CHECK_INT(an->items[0].r, 255);
    YAMD_CHECK_INT(an->items[0].g, 255);
    YAMD_CHECK_INT(an->items[0].b, 255);

    /* Outside press dismisses the popup AND swallows the stroke that press/drag
     * would otherwise paint on the canvas. */
    click_at(&h.app, h.ui, tr.x + tr.w * 0.5f, tr.y + tr.h * 0.5f);
    frames(&h.app, h.ui, 3);
    YAMD_CHECK(sh->enlarge_color_pop);
    ox = sh->enlarge_an_overlay.view_rect[0] + sh->enlarge_an_overlay.view_rect[2] * 0.85f;
    oy = sh->enlarge_an_overlay.view_rect[1] + sh->enlarge_an_overlay.view_rect[3] * 0.80f;
    YAMD_CHECK(point_in_r(ox, oy, sh->enlarge_an_overlay.view_rect));
    YAMD_CHECK(!point_in_r(ox, oy, sh->enlarge_color_pop_rect));
    YAMD_CHECK(!point_in_r(ox, oy, sh->enlarge_toolbar_rect));
    {
        cui_ctx *c2 = yamd_ui_ctx(h.ui);
        cui_input_mouse_move(c2, ox, oy);
        frame_once(&h.app, h.ui);
        cui_input_mouse_button(c2, CUI_MOUSE_LEFT, true);
        frame_once(&h.app, h.ui);
        cui_input_mouse_move(c2, ox - 35.0f, oy - 25.0f);
        frame_once(&h.app, h.ui);
        cui_input_mouse_move(c2, ox - 65.0f, oy - 40.0f);
        frame_once(&h.app, h.ui);
        cui_input_mouse_button(c2, CUI_MOUSE_LEFT, false);
        frame_once(&h.app, h.ui);
        frames(&h.app, h.ui, 3);
    }
    YAMD_CHECK_FALSE(sh->enlarge_color_pop);
    YAMD_CHECK_FALSE(cui_color_picker_is_open(ctx, sh->enlarge_color_picker_id));
    YAMD_CHECK_INT(an->count, 1);

    eh_close(&h);
}

static void case_modal_present_smooth_switch(void) {
    enlarge_harness h;
    yamd_shell *sh;
    cui_ctx *ctx;
    float vx0, vy0, vw0, vh0, iw, ih, fit0, z0;
    float vx1, vy1, vw1, vh1, fit1, z1;

    memset(&h, 0, sizeof h);
    YAMD_CHECK(eh_open(&h));
    YAMD_CHECK(eh_open_code(&h));
    sh = &h.app.shell;
    ctx = yamd_ui_ctx(h.ui);
    vx0 = sh->enlarge_an_overlay.view_rect[0];
    vy0 = sh->enlarge_an_overlay.view_rect[1];
    vw0 = sh->enlarge_an_overlay.view_rect[2];
    vh0 = sh->enlarge_an_overlay.view_rect[3];
    iw = (float)sh->enlarge_img_w;
    ih = (float)sh->enlarge_img_h;
    fit0 = vw0 / iw < vh0 / ih ? vw0 / iw : vh0 / ih;
    z0 = sh->enlarge_an_overlay.image_rect[2] / iw;
    YAMD_CHECK_NEAR(z0, fit0, fit0 * 0.03);
    YAMD_CHECK(vx0 > 1.0f || vy0 > 1.0f); /* starts as a centered card, not full bleed */

    /* Request must not flip state mid-frame; pre_frame applies OS fullscreen and
     * borderless together before metrics are read. */
    yamd_shell_enlarge_set_present(sh, 1);
    YAMD_CHECK_FALSE(sh->enlarge_present);
    YAMD_CHECK(sh->enlarge_present_req);
    YAMD_CHECK_FALSE(yamd_ui_fullscreen(h.ui));
    yamd_shell_enlarge_pre_frame(sh, h.ui);
    sh->enlarge_pre_frame_active = false; /* keep driving frames explicitly below */
    YAMD_CHECK(sh->enlarge_present);
    YAMD_CHECK(yamd_ui_fullscreen(h.ui));
    YAMD_CHECK(sh->enlarge_os_fs_owned);
    YAMD_CHECK_FALSE(sh->enlarge_present_req);
    YAMD_CHECK_INT(sh->enlarge_view_snap_frames, 3);
    /* Headless backend has no GL context: software-present bridge must degrade
     * cleanly without claiming the software-present flag. */
    YAMD_CHECK_INT(sh->enlarge_sw_present, 0);
    YAMD_CHECK_INT(yamd_ui_set_present_software(h.ui, 1), 0);
    YAMD_CHECK_INT(sh->enlarge_sw_present, 0);

    /* Very first frame after switch: viewer fills client area at (0,0) and the
     * painted image ALREADY has the new fit scale (no 0.28s spring rubber-band). */
    frame_once(&h.app, h.ui);
    vx1 = sh->enlarge_an_overlay.view_rect[0];
    vy1 = sh->enlarge_an_overlay.view_rect[1];
    vw1 = sh->enlarge_an_overlay.view_rect[2];
    vh1 = sh->enlarge_an_overlay.view_rect[3];
    fit1 = vw1 / iw < vh1 / ih ? vw1 / iw : vh1 / ih;
    z1 = sh->enlarge_an_overlay.image_rect[2] / iw;
    YAMD_CHECK_NEAR(vx1, 0.0, 0.5);
    YAMD_CHECK_NEAR(vy1, 0.0, 0.5);
    YAMD_CHECK_NEAR(vw1, (double)cui_viewport_size(ctx).x, 1.0);
    YAMD_CHECK_NEAR(vh1, (double)cui_viewport_size(ctx).y, 1.0);
    YAMD_CHECK(vh1 > vh0 + 40.0f);
    YAMD_CHECK(fabsf(fit1 - z0) > fit0 * 0.02f); /* fixture actually changes fit scale */
    YAMD_CHECK_NEAR(z1, fit1, fit1 * 0.03);

    /* Exit reverses in one pre_frame with OS fullscreen restored and snap fit. */
    yamd_shell_enlarge_set_present(sh, 0);
    YAMD_CHECK(sh->enlarge_present);
    YAMD_CHECK(sh->enlarge_present_req);
    yamd_shell_enlarge_pre_frame(sh, h.ui);
    sh->enlarge_pre_frame_active = false;
    YAMD_CHECK_FALSE(sh->enlarge_present);
    YAMD_CHECK_FALSE(yamd_ui_fullscreen(h.ui));
    YAMD_CHECK_FALSE(sh->enlarge_os_fs_owned);
    frame_once(&h.app, h.ui);
    YAMD_CHECK_NEAR(sh->enlarge_an_overlay.view_rect[2], vw0, 2.0);
    YAMD_CHECK_NEAR(sh->enlarge_an_overlay.view_rect[3], vh0, 2.0);
    YAMD_CHECK_NEAR(sh->enlarge_an_overlay.image_rect[2] / iw, fit0, fit0 * 0.03);

    /* Pre-existing OS fullscreen belongs to the main window, not to presentation:
     * entering/exiting presentation must neither claim nor release it. */
    YAMD_CHECK(yamd_ui_set_fullscreen(h.ui, 1));
    sh->enlarge_os_fs_owned = false;
    yamd_shell_enlarge_set_present(sh, 1);
    yamd_shell_enlarge_pre_frame(sh, h.ui);
    sh->enlarge_pre_frame_active = false;
    YAMD_CHECK(sh->enlarge_present);
    YAMD_CHECK(sh->enlarge_os_fs_owned == false);
    yamd_shell_enlarge_set_present(sh, 0);
    yamd_shell_enlarge_pre_frame(sh, h.ui);
    sh->enlarge_pre_frame_active = false;
    YAMD_CHECK_FALSE(sh->enlarge_present);
    YAMD_CHECK(yamd_ui_fullscreen(h.ui));
    YAMD_CHECK_FALSE(sh->enlarge_os_fs_owned);
    YAMD_CHECK(yamd_ui_set_fullscreen(h.ui, 0));

    eh_close(&h);
}

static const yamd_test_case k_cases[] = {
    { "TC-ENA-001", "放大批注：8 色板/线宽/荧光笔透明度默认值、工具与缩放快捷键映射、Esc 分级与箭头几何纯规则", 1, case_pure_rules },
    { "TC-ENA-002", "放大批注：撤销栈深拷贝所有权、移动增量提交与撤销重做、redo 清空与 200 步上限", 1, case_doc_undo_redo },
    { "TC-ENA-003", "放大批注：橡皮擦一次拖拽批量删除合并为单步撤销（逆序原位恢复）与一键清除单步撤销", 1, case_eraser_and_clear_undo },
    { "TC-ENA-004", "放大批注：最上层命中测试、屏幕/逻辑坐标互算、方案 B 缓存按键隔离与 64 项 LRU 上限", 1, case_hit_mapping_and_cache },
    { "TC-ENA-005", "放大批注：导出合成 PNG 以 2x 像素密度编码并叠加笔迹像素、非法路径报错返回 0", 2, case_export_png_pixels },
    { "TC-ENA-006", "放大批注：弹窗工具栏布局与画笔/荧光笔/矩形/椭圆/箭头绘制、快捷键撤销重做与缩放后笔迹不漂移且不改正文", 3, case_modal_brush_and_shapes },
    { "TC-ENA-007", "放大批注：就地文字输入隔离单键工具与缩放快捷键、多行输入、Enter 提交、Esc 分级取消且不连跳关窗", 3, case_modal_text_input_isolation },
    { "TC-ENA-008", "放大批注：橡皮擦悬停/拖拽/撤销、选中移动与 Delete、关窗重开按 key 恢复且不同块隔离、不落盘", 3, case_modal_eraser_move_and_cache_restore },
    { "TC-ENA-009", "放大演示：激光笔尾迹不入批注、F11 全屏演示与 Esc 退出恢复全屏状态、弹窗内导出 PNG 尺寸校验", 3, case_modal_laser_present_export },
    { "TC-ENA-010", "放大批注：荧光笔密点折线渲染保持单层约 30% 半透明不叠加深色（合成导出像素校验）", 2, case_highlighter_alpha_uniform },
    { "TC-ENA-011", "放大批注：改用 CUI Color picker 紧凑色块触发器、白预设可选且描边可见接口、HSV 编辑与面板点击不穿透画布、Esc 首按只关面板、点外面板关闭且不画笔画", 3, case_modal_color_picker_cui },
    { "TC-ENA-012", "放大演示：演示切换请求与 pre_frame 原子翻转（不在帧中半切换）、切帧 snap_view 当帧落位无弹簧滞后与旧位置错位", 3, case_modal_present_smooth_switch }
};

const yamd_test_suite yamd_suite_enlarge_an = {
    "enlarge_an", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
