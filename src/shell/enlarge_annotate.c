#include "shell/enlarge_annotate.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/png.h"
#include "core/utf8.h"
#include "service/image_manage.h"
#include "shell/ui_cui.h"

#define AN_PI 3.14159265358979323846

static void an_err(char *err, size_t cap, const char *msg) {
    if (err && cap > 0) snprintf(err, cap, "%s", msg ? msg : "");
}

static char *an_strdup(const char *s) {
    size_t n = s ? strlen(s) : 0;
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n > 0) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

/* Releases heap fields owned by an item slot, not the slot itself. */
static void item_release(yamd_an_item *it) {
    if (!it) return;
    free(it->pts);
    free(it->text);
    it->pts = NULL;
    it->text = NULL;
    it->npts = 0;
}

void yamd_an_item_init(yamd_an_item *it) {
    if (!it) return;
    memset(it, 0, sizeof *it);
    it->kind = YAMD_AN_KIND_STROKE;
    it->r = 0xEF;
    it->g = 0x44;
    it->b = 0x44;
    it->a = 255;
    it->width = YAMD_AN_LINE_MEDIUM;
    it->font_size = YAMD_AN_FONT_SIZE;
}

void yamd_an_item_free(yamd_an_item *it) {
    item_release(it);
}

int yamd_an_item_copy(yamd_an_item *dst, const yamd_an_item *src) {
    float *pts = NULL;
    char *text = NULL;
    if (!dst || !src) return -1;
    if (src->npts > 0 && src->pts) {
        pts = (float *)malloc((size_t)src->npts * 2u * sizeof(float));
        if (!pts) return -1;
        memcpy(pts, src->pts, (size_t)src->npts * 2u * sizeof(float));
    }
    if (src->text) {
        text = an_strdup(src->text);
        if (!text) {
            free(pts);
            return -1;
        }
    }
    *dst = *src;
    dst->pts = pts;
    dst->text = text;
    return 0;
}

float yamd_an_item_width(const yamd_an_item *it) {
    if (!it) return YAMD_AN_LINE_MEDIUM;
    return it->highlighter ? it->width * 4.0f : it->width;
}

uint8_t yamd_an_item_alpha(const yamd_an_item *it) {
    if (!it) return 255;
    return it->highlighter ? (uint8_t)YAMD_AN_HIGHLIGHTER_ALPHA : it->a;
}

void yamd_an_text_size(const char *text, float font_size, float *w, float *h) {
    float max_w = 0.0f, line_w = 0.0f;
    int lines = 1;
    size_t i = 0, n = text ? strlen(text) : 0;
    if (!(font_size > 0.0f)) font_size = YAMD_AN_FONT_SIZE;
    while (i < n) {
        uint32_t cp = 0;
        int bytes = yamd_utf8_decode(text, n, i, &cp);
        if (bytes <= 0) {
            cp = (unsigned char)text[i];
            bytes = 1;
        }
        if (cp == '\n') {
            if (line_w > max_w) max_w = line_w;
            line_w = 0.0f;
            lines++;
        } else if (cp == ' ' || cp == '\t') {
            line_w += font_size * 0.33f;
        } else if (cp >= 0x2E80u) {
            line_w += font_size;
        } else {
            line_w += font_size * 0.56f;
        }
        i += (size_t)bytes;
    }
    if (line_w > max_w) max_w = line_w;
    if (w) *w = max_w > font_size * 0.6f ? max_w : font_size * 0.6f;
    if (h) *h = (float)lines * font_size * YAMD_AN_LINE_HEIGHT_MUL;
}

static double dist_point_seg(float px, float py, float ax, float ay, float bx, float by) {
    double dx = (double)bx - ax, dy = (double)by - ay;
    double len2 = dx * dx + dy * dy;
    double t = 0.0, cx, cy;
    if (len2 > 1e-12) {
        t = ((double)(px - ax) * dx + (double)(py - ay) * dy) / len2;
        if (t < 0.0) t = 0.0;
        if (t > 1.0) t = 1.0;
    }
    cx = (double)ax + t * dx;
    cy = (double)ay + t * dy;
    return hypot((double)px - cx, (double)py - cy);
}

void yamd_an_arrow_head(float x0, float y0, float x1, float y1, float width,
                        float *p1x, float *p1y, float *p2x, float *p2y, float *len) {
    float dx = x1 - x0, dy = y1 - y0;
    float seg = sqrtf(dx * dx + dy * dy);
    float L = width * 3.5f;
    float c = 1.0f, s = 0.0f;
    if (L < 12.0f) L = 12.0f;
    if (seg > 1e-4f) {
        if (L > seg) L = seg;
        c = dx / seg;
        s = dy / seg;
    }
    if (p1x) *p1x = x1 - c * L - s * (L * 0.45f);
    if (p1y) *p1y = y1 - s * L + c * (L * 0.45f);
    if (p2x) *p2x = x1 - c * L + s * (L * 0.45f);
    if (p2y) *p2y = y1 - s * L - c * (L * 0.45f);
    if (len) *len = L;
}

void yamd_an_item_bounds(const yamd_an_item *it, float *bx0, float *by0, float *bx1, float *by1) {
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f, pad = 0.0f;
    if (!it) {
        if (bx0) *bx0 = 0.0f;
        if (by0) *by0 = 0.0f;
        if (bx1) *bx1 = 0.0f;
        if (by1) *by1 = 0.0f;
        return;
    }
    if (it->kind == YAMD_AN_KIND_STROKE && it->npts > 0 && it->pts) {
        int i;
        x0 = x1 = it->pts[0];
        y0 = y1 = it->pts[1];
        for (i = 1; i < it->npts; i++) {
            float px = it->pts[i * 2], py = it->pts[i * 2 + 1];
            if (px < x0) x0 = px;
            if (px > x1) x1 = px;
            if (py < y0) y0 = py;
            if (py > y1) y1 = py;
        }
        pad = yamd_an_item_width(it) * 0.5f + 1.0f;
    } else if (it->kind == YAMD_AN_KIND_TEXT) {
        yamd_an_text_size(it->text, it->font_size, &x1, &y1);
        x1 += it->x0;
        y1 += it->y0;
        x0 = it->x0;
        y0 = it->y0;
    } else {
        x0 = it->x0 < it->x1 ? it->x0 : it->x1;
        x1 = it->x0 > it->x1 ? it->x0 : it->x1;
        y0 = it->y0 < it->y1 ? it->y0 : it->y1;
        y1 = it->y0 > it->y1 ? it->y0 : it->y1;
        pad = yamd_an_item_width(it) * 0.5f;
        if (it->kind == YAMD_AN_KIND_ARROW) {
            float p1x, p1y, p2x, p2y;
            yamd_an_arrow_head(it->x0, it->y0, it->x1, it->y1, it->width,
                               &p1x, &p1y, &p2x, &p2y, NULL);
            if (p1x < x0) x0 = p1x;
            if (p2x < x0) x0 = p2x;
            if (p1x > x1) x1 = p1x;
            if (p2x > x1) x1 = p2x;
            if (p1y < y0) y0 = p1y;
            if (p2y < y0) y0 = p2y;
            if (p1y > y1) y1 = p1y;
            if (p2y > y1) y1 = p2y;
        }
    }
    if (bx0) *bx0 = x0 - pad;
    if (by0) *by0 = y0 - pad;
    if (bx1) *bx1 = x1 + pad;
    if (by1) *by1 = y1 + pad;
}

void yamd_an_item_translate(yamd_an_item *it, float dx, float dy) {
    int i;
    if (!it) return;
    it->x0 += dx;
    it->x1 += dx;
    it->y0 += dy;
    it->y1 += dy;
    if (it->pts) {
        for (i = 0; i < it->npts; i++) {
            it->pts[i * 2] += dx;
            it->pts[i * 2 + 1] += dy;
        }
    }
}

int yamd_an_hit_item(const yamd_an_item *it, float lx, float ly, float tol_logical) {
    float half_w, tol;
    if (!it || tol_logical < 0.0f) return 0;
    half_w = yamd_an_item_width(it) * 0.5f;
    tol = tol_logical + half_w;
    if (it->kind == YAMD_AN_KIND_STROKE) {
        int i;
        if (!it->pts || it->npts <= 0) return 0;
        if (it->npts == 1)
            return dist_point_seg(lx, ly, it->pts[0], it->pts[1], it->pts[0], it->pts[1]) <= tol;
        for (i = 0; i + 1 < it->npts; i++) {
            if (dist_point_seg(lx, ly, it->pts[i * 2], it->pts[i * 2 + 1],
                               it->pts[i * 2 + 2], it->pts[i * 2 + 3]) <= tol)
                return 1;
        }
        return 0;
    }
    if (it->kind == YAMD_AN_KIND_RECT) {
        float x0 = it->x0 < it->x1 ? it->x0 : it->x1;
        float x1 = it->x0 > it->x1 ? it->x0 : it->x1;
        float y0 = it->y0 < it->y1 ? it->y0 : it->y1;
        float y1 = it->y0 > it->y1 ? it->y0 : it->y1;
        if (lx >= x0 - tol && lx <= x1 + tol && ly >= y0 - tol && ly <= y1 + tol) return 1;
        return 0;
    }
    if (it->kind == YAMD_AN_KIND_ELLIPSE) {
        float cx = (it->x0 + it->x1) * 0.5f, cy = (it->y0 + it->y1) * 0.5f;
        float rx = fabsf(it->x1 - it->x0) * 0.5f, ry = fabsf(it->y1 - it->y0) * 0.5f;
        float m, r;
        if (rx < 1e-3f || ry < 1e-3f)
            return dist_point_seg(lx, ly, it->x0, it->y0, it->x1, it->y1) <= tol;
        m = rx < ry ? rx : ry;
        r = hypotf((lx - cx) / rx, (ly - cy) / ry);
        if (r <= 1.0f) return 1; /* interior click selects/erases the ellipse too */
        return fabsf(r - 1.0f) * m <= tol;
    }
    if (it->kind == YAMD_AN_KIND_ARROW) {
        float p1x, p1y, p2x, p2y;
        float sx0 = it->x0, sy0 = it->y0, sx1 = it->x1, sy1 = it->y1;
        yamd_an_arrow_head(sx0, sy0, sx1, sy1, it->width, &p1x, &p1y, &p2x, &p2y, NULL);
        if (dist_point_seg(lx, ly, sx0, sy0, sx1, sy1) <= tol) return 1;
        /* Inside the arrowhead triangle counts as a hit too. */
        {
            double a = (double)(lx - p1x) * (p2y - p1y) - (double)(ly - p1y) * (p2x - p1x);
            double b = (double)(lx - p2x) * (sy1 - p2y) - (double)(ly - p2y) * (sx1 - p2x);
            double c = (double)(lx - sx1) * (p1y - sy1) - (double)(ly - sy1) * (p1x - sx1);
            if ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0)) return 1;
        }
        return dist_point_seg(lx, ly, p1x, p1y, sx1, sy1) <= tol ||
               dist_point_seg(lx, ly, p2x, p2y, sx1, sy1) <= tol;
    }
    if (it->kind == YAMD_AN_KIND_TEXT) {
        float bx0, by0, bx1, by1;
        yamd_an_item_bounds(it, &bx0, &by0, &bx1, &by1);
        return lx >= bx0 - tol_logical && lx <= bx1 + tol_logical &&
               ly >= by0 - tol_logical && ly <= by1 + tol_logical;
    }
    return 0;
}

int yamd_an_hit_test(const yamd_an_doc *doc, float lx, float ly, float tol_logical,
                     uint64_t *hit_id) {
    int i;
    if (hit_id) *hit_id = 0;
    if (!doc) return 0;
    for (i = doc->count - 1; i >= 0; i--) {
        if (yamd_an_hit_item(&doc->items[i], lx, ly, tol_logical)) {
            if (hit_id) *hit_id = doc->items[i].id;
            return 1;
        }
    }
    return 0;
}

void yamd_an_to_screen(cui_rect image_rect, float lw, float lh, float lx, float ly,
                       float *sx, float *sy) {
    float zx = lw > 0.0f ? image_rect.w / lw : 1.0f;
    float zy = lh > 0.0f ? image_rect.h / lh : 1.0f;
    if (sx) *sx = image_rect.x + lx * zx;
    if (sy) *sy = image_rect.y + ly * zy;
}

void yamd_an_to_logical(cui_rect image_rect, float lw, float lh, float sx, float sy,
                        float *lx, float *ly) {
    float zx = lw > 0.0f && image_rect.w > 0.0f ? image_rect.w / lw : 1.0f;
    float zy = lh > 0.0f && image_rect.h > 0.0f ? image_rect.h / lh : 1.0f;
    if (lx) *lx = (sx - image_rect.x) / zx;
    if (ly) *ly = (sy - image_rect.y) / zy;
}

static const uint8_t k_palette[8][3] = {
    { 0xEF, 0x44, 0x44 }, /* #EF4444 default red */
    { 0xF9, 0x73, 0x16 }, /* orange */
    { 0xEA, 0xB3, 0x08 }, /* yellow */
    { 0x22, 0xC5, 0x5E }, /* green */
    { 0x3B, 0x82, 0xF6 }, /* blue */
    { 0xA8, 0x55, 0xF7 }, /* purple */
    { 0x1F, 0x29, 0x37 }, /* near black */
    { 0xFF, 0xFF, 0xFF }  /* white */
};

uint8_t yamd_an_palette_rgba(int index, int channel) {
    if (index < 0 || index >= 8) index = 0;
    if (channel < 0 || channel > 2) channel = 0;
    return k_palette[index][channel];
}

cui_color yamd_an_palette_color(int index) {
    cui_color c = { yamd_an_palette_rgba(index, 0), yamd_an_palette_rgba(index, 1),
                    yamd_an_palette_rgba(index, 2), 255 };
    return c;
}

float yamd_an_width_step(int index) {
    if (index == 0) return YAMD_AN_LINE_THIN;
    if (index == 2) return YAMD_AN_LINE_THICK;
    return YAMD_AN_LINE_MEDIUM;
}

int yamd_an_key_to_tool(int key, int mods, bool text_focused) {
    if (text_focused || (mods & (CUI_MOD_CTRL | CUI_MOD_ALT | CUI_MOD_SUPER)) != 0)
        return YAMD_AN_TOOL_COUNT;
    switch ((cui_key)key) {
    case CUI_KEY_V: return YAMD_AN_TOOL_SELECT;
    case CUI_KEY_B: return YAMD_AN_TOOL_BRUSH;
    case CUI_KEY_H: return YAMD_AN_TOOL_HIGHLIGHTER;
    case CUI_KEY_R: return YAMD_AN_TOOL_RECT;
    case CUI_KEY_O: return YAMD_AN_TOOL_ELLIPSE;
    case CUI_KEY_A: return YAMD_AN_TOOL_ARROW;
    case CUI_KEY_T: return YAMD_AN_TOOL_TEXT;
    case CUI_KEY_E: return YAMD_AN_TOOL_ERASER;
    case CUI_KEY_L: return YAMD_AN_TOOL_LASER;
    default: return YAMD_AN_TOOL_COUNT;
    }
}

int yamd_an_key_to_zoom(int key, int mods, bool text_focused) {
    if (text_focused || (mods & (CUI_MOD_CTRL | CUI_MOD_ALT | CUI_MOD_SUPER)) != 0) return 0;
    switch ((cui_key)key) {
    case CUI_KEY_EQUAL: return 1;
    case CUI_KEY_MINUS: return -1;
    case CUI_KEY_0: return 2;
    case CUI_KEY_1: return 3;
    default: return 0;
    }
}

int yamd_an_escape_action(bool text_editing, bool drafting, bool present,
                          int tool, bool has_selected) {
    if (text_editing || drafting) return YAMD_AN_ESC_CANCEL_EDIT;
    if (present) return YAMD_AN_ESC_EXIT_PRESENT;
    if (tool != YAMD_AN_TOOL_SELECT) return YAMD_AN_ESC_TO_SELECT;
    if (has_selected) return YAMD_AN_ESC_CLEAR_SELECTION;
    return YAMD_AN_ESC_CLOSE;
}

/* ------------------------------------------------------------------------ */
/* Document + command stack                                                 */
/* ------------------------------------------------------------------------ */

static void cmd_release(yamd_an_cmd *c) {
    int i;
    if (!c) return;
    for (i = 0; i < c->count; i++) item_release(&c->items[i]);
    free(c->items);
    free(c->indices);
    memset(c, 0, sizeof *c);
}

static void cmd_stack_clear(yamd_an_cmd *stack, int *count) {
    int i;
    if (!stack || !count) return;
    for (i = 0; i < *count; i++) cmd_release(&stack[i]);
    *count = 0;
}

/* Takes ownership of an allocated command (moves struct, clears source). */
static void cmd_stack_push(yamd_an_cmd *stack, int *count, yamd_an_cmd *cmd) {
    if (*count >= YAMD_AN_UNDO_MAX) {
        cmd_release(&stack[0]);
        memmove(&stack[0], &stack[1], (size_t)(YAMD_AN_UNDO_MAX - 1) * sizeof(yamd_an_cmd));
        *count = YAMD_AN_UNDO_MAX - 1;
    }
    stack[*count] = *cmd;
    memset(cmd, 0, sizeof *cmd);
    (*count)++;
}

static int doc_reserve(yamd_an_doc *doc, int need) {
    yamd_an_item *ni;
    int ncap;
    if (need <= doc->cap) return 0;
    ncap = doc->cap > 0 ? doc->cap * 2 : 16;
    while (ncap < need) ncap *= 2;
    ni = (yamd_an_item *)realloc(doc->items, (size_t)ncap * sizeof *ni);
    if (!ni) return -1;
    doc->items = ni;
    doc->cap = ncap;
    return 0;
}

/* Moves an item out of doc without freeing its buffers. */
static yamd_an_item doc_take_at(yamd_an_doc *doc, int idx) {
    yamd_an_item it;
    memset(&it, 0, sizeof it);
    if (!doc || idx < 0 || idx >= doc->count) return it;
    it = doc->items[idx];
    if (idx + 1 < doc->count)
        memmove(&doc->items[idx], &doc->items[idx + 1],
                (size_t)(doc->count - idx - 1) * sizeof(yamd_an_item));
    doc->count--;
    memset(&doc->items[doc->count], 0, sizeof(yamd_an_item));
    return it;
}

/* Moves ownership from slot into doc at idx; zeroes slot on success. */
static int doc_insert_take(yamd_an_doc *doc, int idx, yamd_an_item *slot) {
    if (!doc || !slot || doc_reserve(doc, doc->count + 1) != 0) return -1;
    if (idx < 0) idx = 0;
    if (idx > doc->count) idx = doc->count;
    if (idx < doc->count)
        memmove(&doc->items[idx + 1], &doc->items[idx],
                (size_t)(doc->count - idx) * sizeof(yamd_an_item));
    {
        /* Keep the id in the command slot: REMOVE/CLEAR redo re-finds the
         * item by id after undo moved its heap buffers into the document. */
        uint64_t keep_id = slot->id;
        doc->items[idx] = *slot;
        memset(slot, 0, sizeof *slot);
        slot->id = keep_id;
    }
    doc->count++;
    return 0;
}

static int doc_index_of(const yamd_an_doc *doc, uint64_t id) {
    int i;
    if (!doc || id == 0) return -1;
    for (i = 0; i < doc->count; i++) {
        if (doc->items[i].id == id) return i;
    }
    return -1;
}

static void pend_release_all(yamd_an_doc *doc) {
    int i;
    for (i = 0; i < doc->pend_count; i++) item_release(&doc->pend[i]);
    doc->pend_count = 0;
}

void yamd_an_doc_init(yamd_an_doc *doc) {
    if (!doc) return;
    memset(doc, 0, sizeof *doc);
    doc->next_id = 1;
}

void yamd_an_doc_free(yamd_an_doc *doc) {
    int i;
    if (!doc) return;
    for (i = 0; i < doc->count; i++) item_release(&doc->items[i]);
    free(doc->items);
    cmd_stack_clear(doc->undo, &doc->undo_count);
    cmd_stack_clear(doc->redo, &doc->redo_count);
    pend_release_all(doc);
    free(doc->pend);
    free(doc->pend_idx);
    memset(doc, 0, sizeof *doc);
}

yamd_an_item *yamd_an_doc_find(yamd_an_doc *doc, uint64_t id) {
    int i = doc_index_of(doc, id);
    return i >= 0 ? &doc->items[i] : NULL;
}

const yamd_an_item *yamd_an_doc_find_const(const yamd_an_doc *doc, uint64_t id) {
    int i = doc_index_of(doc, id);
    return i >= 0 ? &doc->items[i] : NULL;
}

static void clear_redo(yamd_an_doc *doc) {
    cmd_stack_clear(doc->redo, &doc->redo_count);
}

uint64_t yamd_an_doc_add(yamd_an_doc *doc, const yamd_an_item *item) {
    yamd_an_item copy;
    yamd_an_cmd cmd;
    int idx;
    if (!doc || !item) return 0;
    memset(&cmd, 0, sizeof cmd);
    if (doc->next_id == 0) doc->next_id = 1;
    if (yamd_an_item_copy(&copy, item) != 0) return 0;
    copy.id = doc->next_id++;
    if (doc_reserve(doc, doc->count + 1) != 0) {
        item_release(&copy);
        return 0;
    }
    /* Allocate command slot before touching doc so OOM leaves doc unchanged. */
    cmd.items = (yamd_an_item *)calloc(1, sizeof(yamd_an_item));
    cmd.indices = (int *)malloc(sizeof(int));
    if (!cmd.items || !cmd.indices) {
        free(cmd.items);
        free(cmd.indices);
        item_release(&copy);
        return 0;
    }
    idx = doc->count;
    doc->items[idx] = copy; /* ownership moved into doc */
    doc->count++;
    cmd.kind = YAMD_AN_CMD_ADD;
    cmd.item_id = copy.id;
    cmd.indices[0] = idx;
    cmd.count = 1;
    clear_redo(doc);
    cmd_stack_push(doc->undo, &doc->undo_count, &cmd);
    return copy.id;
}

int yamd_an_doc_remove(yamd_an_doc *doc, uint64_t id) {
    int idx = doc_index_of(doc, id);
    yamd_an_cmd cmd;
    if (idx < 0) return 0;
    memset(&cmd, 0, sizeof cmd);
    cmd.items = (yamd_an_item *)calloc(1, sizeof(yamd_an_item));
    cmd.indices = (int *)malloc(sizeof(int));
    if (!cmd.items || !cmd.indices) {
        free(cmd.items);
        free(cmd.indices);
        return 0;
    }
    cmd.items[0] = doc_take_at(doc, idx);
    cmd.indices[0] = idx;
    cmd.count = 1;
    cmd.kind = YAMD_AN_CMD_REMOVE;
    clear_redo(doc);
    cmd_stack_push(doc->undo, &doc->undo_count, &cmd);
    return 1;
}

void yamd_an_doc_move(yamd_an_doc *doc, uint64_t id, float dx, float dy) {
    yamd_an_item *it = yamd_an_doc_find(doc, id);
    if (it) yamd_an_item_translate(it, dx, dy);
}

int yamd_an_doc_commit_move(yamd_an_doc *doc, uint64_t id, float dx, float dy) {
    yamd_an_cmd cmd;
    if (!doc || (dx == 0.0f && dy == 0.0f) || doc_index_of(doc, id) < 0) return 0;
    memset(&cmd, 0, sizeof cmd);
    cmd.kind = YAMD_AN_CMD_MOVE;
    cmd.item_id = id;
    cmd.dx = dx;
    cmd.dy = dy;
    clear_redo(doc);
    cmd_stack_push(doc->undo, &doc->undo_count, &cmd);
    return 1;
}

void yamd_an_doc_begin_batch(yamd_an_doc *doc) {
    if (!doc) return;
    pend_release_all(doc);
    doc->batching = true;
}

static int pend_push_taken(yamd_an_doc *doc, yamd_an_item it, int orig_idx) {
    if (doc->pend_count == doc->pend_cap) {
        int ncap = doc->pend_cap > 0 ? doc->pend_cap * 2 : 16;
        yamd_an_item *ni = (yamd_an_item *)malloc((size_t)ncap * sizeof *ni);
        int *idx = (int *)malloc((size_t)ncap * sizeof *idx);
        if (!ni || !idx) {
            free(ni);
            free(idx);
            return -1;
        }
        if (doc->pend_count > 0) {
            memcpy(ni, doc->pend, (size_t)doc->pend_count * sizeof *ni);
            memcpy(idx, doc->pend_idx, (size_t)doc->pend_count * sizeof *idx);
        }
        free(doc->pend);
        free(doc->pend_idx);
        doc->pend = ni;
        doc->pend_idx = idx;
        doc->pend_cap = ncap;
    }
    doc->pend[doc->pend_count] = it;
    doc->pend_idx[doc->pend_count] = orig_idx;
    doc->pend_count++;
    return 0;
}

int yamd_an_doc_erase_at(yamd_an_doc *doc, float lx, float ly, float tol_logical) {
    int i, removed = 0, was_batching;
    if (!doc) return 0;
    was_batching = doc->batching;
    if (!was_batching) {
        doc->batching = true;
        pend_release_all(doc);
    }
    /* Iterate from the end so removing index i never shifts indices < i:
     * recorded indices are original pre-erase indices in descending order. */
    for (i = doc->count - 1; i >= 0; i--) {
        if (yamd_an_hit_item(&doc->items[i], lx, ly, tol_logical)) {
            yamd_an_item taken = doc_take_at(doc, i);
            if (pend_push_taken(doc, taken, i) != 0) {
                (void)doc_insert_take(doc, i, &taken);
                continue;
            }
            removed++;
        }
    }
    if (!was_batching) {
        if (removed > 0) (void)yamd_an_doc_end_batch(doc);
        doc->batching = false;
    }
    return removed;
}

int yamd_an_doc_end_batch(yamd_an_doc *doc) {
    yamd_an_cmd cmd;
    int n;
    if (!doc) return 0;
    n = doc->pend_count;
    doc->batching = false;
    if (n == 0) return 0;
    /* pend already holds items in descending original index order, which is
     * the exact reverse-insertion order needed by undo. */
    memset(&cmd, 0, sizeof cmd);
    cmd.kind = YAMD_AN_CMD_REMOVE;
    cmd.items = doc->pend;
    cmd.indices = doc->pend_idx;
    cmd.count = n;
    doc->pend = NULL;
    doc->pend_idx = NULL;
    doc->pend_count = 0;
    doc->pend_cap = 0;
    clear_redo(doc);
    cmd_stack_push(doc->undo, &doc->undo_count, &cmd);
    return n;
}

int yamd_an_doc_clear(yamd_an_doc *doc) {
    yamd_an_cmd cmd;
    int i;
    if (!doc || doc->count == 0) return 0;
    memset(&cmd, 0, sizeof cmd);
    cmd.items = doc->items;
    cmd.indices = (int *)malloc((size_t)doc->count * sizeof(int));
    if (!cmd.indices) return 0;
    for (i = 0; i < doc->count; i++) cmd.indices[i] = i;
    cmd.count = doc->count;
    cmd.kind = YAMD_AN_CMD_CLEAR;
    doc->items = NULL;
    doc->count = 0;
    doc->cap = 0;
    clear_redo(doc);
    cmd_stack_push(doc->undo, &doc->undo_count, &cmd);
    return 1;
}

static int cmd_apply_undo(yamd_an_doc *doc, yamd_an_cmd *c) {
    int k;
    switch (c->kind) {
    case YAMD_AN_CMD_ADD: {
        int idx = doc_index_of(doc, c->item_id);
        if (idx < 0) return 0;
        item_release(&c->items[0]);
        c->items[0] = doc_take_at(doc, idx);
        c->indices[0] = idx;
        return 1;
    }
    case YAMD_AN_CMD_REMOVE:
    case YAMD_AN_CMD_CLEAR:
        /* Items were removed in descending original index order (for CLEAR
         * indices are already 0..n-1 ascending in removal array; handle both). */
        if (c->kind == YAMD_AN_CMD_CLEAR) {
            for (k = 0; k < c->count; k++) {
                if (doc_insert_take(doc, c->indices[k], &c->items[k]) != 0) return 0;
            }
        } else {
            for (k = c->count - 1; k >= 0; k--) {
                if (doc_insert_take(doc, c->indices[k], &c->items[k]) != 0) return 0;
            }
        }
        return 1;
    case YAMD_AN_CMD_MOVE:
        yamd_an_doc_move(doc, c->item_id, -c->dx, -c->dy);
        return 1;
    default:
        return 0;
    }
}

static int cmd_apply_redo(yamd_an_doc *doc, yamd_an_cmd *c) {
    int k;
    switch (c->kind) {
    case YAMD_AN_CMD_ADD:
        if (doc_insert_take(doc, c->indices[0], &c->items[0]) != 0) return 0;
        return 1;
    case YAMD_AN_CMD_REMOVE:
    case YAMD_AN_CMD_CLEAR:
        for (k = 0; k < c->count; k++) {
            int idx = doc_index_of(doc, c->items[k].id);
            if (idx < 0) return 0;
            item_release(&c->items[k]);
            c->items[k] = doc_take_at(doc, idx);
        }
        return 1;
    case YAMD_AN_CMD_MOVE:
        yamd_an_doc_move(doc, c->item_id, c->dx, c->dy);
        return 1;
    default:
        return 0;
    }
}

int yamd_an_doc_undo(yamd_an_doc *doc) {
    yamd_an_cmd c;
    if (!doc || doc->undo_count <= 0) return 0;
    c = doc->undo[--doc->undo_count];
    if (!cmd_apply_undo(doc, &c)) {
        /* Roll back stack pointer; keep command intact. */
        doc->undo[doc->undo_count++] = c;
        return 0;
    }
    cmd_stack_push(doc->redo, &doc->redo_count, &c);
    return 1;
}

int yamd_an_doc_redo(yamd_an_doc *doc) {
    yamd_an_cmd c;
    if (!doc || doc->redo_count <= 0) return 0;
    c = doc->redo[--doc->redo_count];
    if (!cmd_apply_redo(doc, &c)) {
        doc->redo[doc->redo_count++] = c;
        return 0;
    }
    cmd_stack_push(doc->undo, &doc->undo_count, &c);
    return 1;
}

int yamd_an_can_undo(const yamd_an_doc *doc) {
    return doc && doc->undo_count > 0;
}

int yamd_an_can_redo(const yamd_an_doc *doc) {
    return doc && doc->redo_count > 0;
}

/* ------------------------------------------------------------------------ */
/* Session cache (方案 B)                                                   */
/* ------------------------------------------------------------------------ */

void yamd_an_cache_init(yamd_an_cache *cache) {
    if (!cache) return;
    memset(cache, 0, sizeof *cache);
}

static void cache_entry_free(yamd_an_cache_entry *e) {
    if (!e) return;
    free(e->doc_key);
    if (e->an) {
        yamd_an_doc_free(e->an);
        free(e->an);
    }
    memset(e, 0, sizeof *e);
}

void yamd_an_cache_free(yamd_an_cache *cache) {
    int i;
    if (!cache) return;
    for (i = 0; i < cache->count; i++) cache_entry_free(&cache->entries[i]);
    free(cache->entries);
    memset(cache, 0, sizeof *cache);
}

static void cache_evict_lru(yamd_an_cache *cache) {
    int i, oldest = 0;
    unsigned best = 0;
    if (cache->count <= 0) return;
    best = cache->entries[0].last_used;
    for (i = 1; i < cache->count; i++) {
        if (cache->entries[i].last_used < best) {
            best = cache->entries[i].last_used;
            oldest = i;
        }
    }
    cache_entry_free(&cache->entries[oldest]);
    if (oldest + 1 < cache->count)
        memmove(&cache->entries[oldest], &cache->entries[oldest + 1],
                (size_t)(cache->count - oldest - 1) * sizeof(yamd_an_cache_entry));
    cache->count--;
}

yamd_an_doc *yamd_an_cache_attach(yamd_an_cache *cache, const char *doc_key, int kind,
                                  long long key_index, size_t src_end) {
    const char *key = doc_key ? doc_key : "";
    int i;
    yamd_an_cache_entry *e;
    if (!cache) return NULL;
    cache->tick++;
    for (i = 0; i < cache->count; i++) {
        e = &cache->entries[i];
        if (e->kind == kind && e->key_index == key_index && strcmp(e->doc_key, key) == 0) {
            e->last_used = cache->tick;
            e->src_end = src_end;
            return e->an;
        }
    }
    if (cache->count >= YAMD_AN_CACHE_MAX) cache_evict_lru(cache);
    if (cache->count == cache->cap) {
        int ncap = cache->cap > 0 ? cache->cap * 2 : 16;
        yamd_an_cache_entry *ne =
            (yamd_an_cache_entry *)realloc(cache->entries, (size_t)ncap * sizeof *ne);
        if (!ne) return NULL;
        cache->entries = ne;
        cache->cap = ncap;
    }
    e = &cache->entries[cache->count];
    memset(e, 0, sizeof *e);
    e->doc_key = an_strdup(key);
    e->an = (yamd_an_doc *)malloc(sizeof(yamd_an_doc));
    if (!e->doc_key || !e->an) {
        cache_entry_free(e);
        return NULL;
    }
    yamd_an_doc_init(e->an);
    e->kind = kind;
    e->key_index = key_index;
    e->src_end = src_end;
    e->last_used = cache->tick;
    cache->count++;
    return e->an;
}

int yamd_an_cache_item_count(const yamd_an_cache *cache, const char *doc_key, int kind,
                             long long key_index) {
    const char *key = doc_key ? doc_key : "";
    int i;
    if (!cache) return -1;
    for (i = 0; i < cache->count; i++) {
        const yamd_an_cache_entry *e = &cache->entries[i];
        if (e->kind == kind && e->key_index == key_index && strcmp(e->doc_key, key) == 0)
            return e->an ? e->an->count : 0;
    }
    return -1;
}

int yamd_an_cache_size(const yamd_an_cache *cache) {
    return cache ? cache->count : 0;
}

/* ------------------------------------------------------------------------ */
/* Vector drawing & laser overlay                                           */
/* ------------------------------------------------------------------------ */

static cui_vec2 map_pt(cui_rect ir, float lw, float lh, float lx, float ly) {
    float sx = 0.0f, sy = 0.0f;
    yamd_an_to_screen(ir, lw, lh, lx, ly, &sx, &sy);
    return (cui_vec2){ sx, sy };
}

void yamd_an_paint_item(cui_ctx *ctx, const yamd_an_item *it, cui_rect image_rect,
                        float lw, float lh, bool selected, bool erase_hover) {
    cui_color col, outline;
    float scale, thick;
    if (!ctx || !it) return;
    scale = (lw > 0.0f && image_rect.w > 0.0f) ? image_rect.w / lw : 1.0f;
    col = (cui_color){ it->r, it->g, it->b, yamd_an_item_alpha(it) };
    thick = yamd_an_item_width(it) * scale;
    if (thick < 0.8f) thick = 0.8f;

    if (it->kind == YAMD_AN_KIND_STROKE) {
        if (it->pts && it->npts > 1) {
            /* Draw the whole polyline in one strip tessellation. Drawing short
             * two-point segments stacks translucent quads at every joint and
             * turns highlighter ink opaque. */
            cui_vec2 local[256];
            cui_vec2 *pts = local;
            int i;
            if (it->npts > 256) {
                pts = (cui_vec2 *)malloc((size_t)it->npts * sizeof(cui_vec2));
                if (!pts) return;
            }
            for (i = 0; i < it->npts; i++)
                pts[i] = map_pt(image_rect, lw, lh, it->pts[i * 2], it->pts[i * 2 + 1]);
            cui_draw_polyline(ctx, pts, it->npts, thick, col, false);
            if (pts != local) free(pts);
        } else if (it->pts && it->npts == 1) {
            cui_vec2 p = map_pt(image_rect, lw, lh, it->pts[0], it->pts[1]);
            cui_draw_circle(ctx, p, thick * 0.5f, col);
        }
    } else if (it->kind == YAMD_AN_KIND_RECT) {
        cui_vec2 a = map_pt(image_rect, lw, lh, it->x0, it->y0);
        cui_vec2 b = map_pt(image_rect, lw, lh, it->x1, it->y1);
        float x = a.x < b.x ? a.x : b.x, y = a.y < b.y ? a.y : b.y;
        float w = fabsf(b.x - a.x), h = fabsf(b.y - a.y);
        cui_draw_rect_border(ctx, (cui_rect){ x, y, w, h }, CUI_CORNERS(0), CUI_TRANSPARENT, col, thick);
    } else if (it->kind == YAMD_AN_KIND_ELLIPSE) {
        enum { SEG = 64 };
        cui_vec2 pts[SEG];
        float cx = (it->x0 + it->x1) * 0.5f, cy = (it->y0 + it->y1) * 0.5f;
        float rx = (it->x1 - it->x0) * 0.5f, ry = (it->y1 - it->y0) * 0.5f;
        int i;
        for (i = 0; i < SEG; i++) {
            double ang = (2.0 * AN_PI * (double)i) / (double)SEG;
            pts[i] = map_pt(image_rect, lw, lh, cx + rx * (float)cos(ang), cy + ry * (float)sin(ang));
        }
        cui_draw_polyline(ctx, pts, SEG, thick, col, true);
    } else if (it->kind == YAMD_AN_KIND_ARROW) {
        float p1x, p1y, p2x, p2y;
        cui_vec2 a = map_pt(image_rect, lw, lh, it->x0, it->y0);
        cui_vec2 tip = map_pt(image_rect, lw, lh, it->x1, it->y1);
        cui_vec2 tri[3];
        yamd_an_arrow_head(it->x0, it->y0, it->x1, it->y1, it->width, &p1x, &p1y, &p2x, &p2y, NULL);
        tri[0] = tip;
        tri[1] = map_pt(image_rect, lw, lh, p1x, p1y);
        tri[2] = map_pt(image_rect, lw, lh, p2x, p2y);
        cui_draw_line(ctx, a, tip, thick, col);
        cui_draw_polygon(ctx, tri, 3, col);
        if (col.a >= 250) cui_draw_circle(ctx, a, thick * 0.5f, col);
    } else if (it->kind == YAMD_AN_KIND_TEXT) {
        const char *text = it->text ? it->text : "";
        size_t n = strlen(text), start = 0, pos = 0;
        float fsize = (it->font_size > 0.0f ? it->font_size : YAMD_AN_FONT_SIZE) * scale;
        int line = 0;
        while (pos <= n) {
            if (pos == n || text[pos] == '\n') {
                if (pos > start) {
                    cui_vec2 p = map_pt(image_rect, lw, lh, it->x0,
                                        it->y0 + (float)line * (it->font_size > 0.0f ? it->font_size : YAMD_AN_FONT_SIZE) * YAMD_AN_LINE_HEIGHT_MUL);
                    cui_draw_text(ctx, CUI_FONT_BODY, fsize, p, col, text + start, (int)(pos - start));
                }
                line++;
                start = pos + 1;
            }
            pos++;
        }
    }

    if (selected || erase_hover) {
        float bx0, by0, bx1, by1;
        yamd_an_item_bounds(it, &bx0, &by0, &bx1, &by1);
        if (bx1 - bx0 < 6.0f) { bx0 -= 3.0f; bx1 += 3.0f; }
        if (by1 - by0 < 6.0f) { by0 -= 3.0f; by1 += 3.0f; }
        {
            cui_vec2 a = map_pt(image_rect, lw, lh, bx0, by0);
            cui_vec2 b = map_pt(image_rect, lw, lh, bx1, by1);
            cui_rect r = { a.x - 4.0f, a.y - 4.0f, (b.x - a.x) + 8.0f, (b.y - a.y) + 8.0f };
            if (erase_hover) {
                outline = (cui_color){ 0xEF, 0x44, 0x44, 255 };
                cui_draw_rect(ctx, r, CUI_CORNERS(3), (cui_color){ 0xEF, 0x44, 0x44, 38 });
                cui_draw_rect_border(ctx, r, CUI_CORNERS(3), CUI_TRANSPARENT, outline, 1.5f);
            } else {
                cui_draw_rect_border(ctx, r, CUI_CORNERS(3), CUI_TRANSPARENT, CUI_COLOR_ACCENT, 1.5f);
            }
        }
    }
}

void yamd_an_overlay_reset(yamd_an_overlay *ov) {
    if (!ov) return;
    memset(ov, 0, sizeof *ov);
    ov->tool = YAMD_AN_TOOL_SELECT;
}

void yamd_an_laser_push(yamd_an_overlay *ov, float lx, float ly, double now_sec) {
    int idx;
    if (!ov) return;
    idx = ov->laser_head;
    ov->laser[idx].lx = lx;
    ov->laser[idx].ly = ly;
    ov->laser[idx].t = now_sec;
    ov->laser_head = (idx + 1) % YAMD_AN_LASER_MAX;
    if (ov->laser_count < YAMD_AN_LASER_MAX) ov->laser_count++;
}

void yamd_an_laser_clear(yamd_an_overlay *ov) {
    if (!ov) return;
    ov->laser_head = 0;
    ov->laser_count = 0;
}

static void paint_laser(cui_ctx *ctx, yamd_an_overlay *ov, cui_rect image_rect, float lw, float lh) {
    double now = cui_time(ctx);
    int drawn = 0, i;
    for (i = 0; i < ov->laser_count; i++) {
        int idx = (ov->laser_head - ov->laser_count + i + 2 * YAMD_AN_LASER_MAX) % YAMD_AN_LASER_MAX;
        double age = now - ov->laser[idx].t;
        if (age >= -0.05 && age <= YAMD_AN_LASER_FADE_SEC) {
            float f = (float)(1.0 - age / YAMD_AN_LASER_FADE_SEC);
            uint8_t a = (uint8_t)(210.0f * f);
            uint8_t halo = (uint8_t)(60.0f * f);
            cui_vec2 p = map_pt(image_rect, lw, lh, ov->laser[idx].lx, ov->laser[idx].ly);
            if (f > 0.0f) {
                cui_draw_circle(ctx, p, 10.0f * f + 4.0f, (cui_color){ 0xEF, 0x44, 0x44, halo });
                if (i + 1 < ov->laser_count) {
                    int nidx = (idx + 1) % YAMD_AN_LASER_MAX;
                    double nage = now - ov->laser[nidx].t;
                    if (nage >= -0.05 && nage <= YAMD_AN_LASER_FADE_SEC &&
                        ov->laser[nidx].t - ov->laser[idx].t <= 0.12) {
                        cui_vec2 q = map_pt(image_rect, lw, lh, ov->laser[nidx].lx, ov->laser[nidx].ly);
                        float dist = hypotf(q.x - p.x, q.y - p.y);
                        if (dist > 1.0f && dist < 140.0f) {
                            float mid_f = f * 0.8f;
                            cui_draw_line(ctx, p, q, 3.0f + 2.0f * mid_f,
                                          (cui_color){ 0xFF, 0x3B, 0x30, (uint8_t)(a * 0.8f) });
                        }
                    }
                }
                cui_draw_circle(ctx, p, 3.5f + 1.5f * f, (cui_color){ 0xFF, 0x3B, 0x30, a });
                drawn++;
            }
        }
    }
    if (drawn > 0) cui_request_wakeup(ctx, 0.03f);
}

void yamd_an_viewer_overlay(cui_ctx *ctx, cui_rect view_rect, cui_rect image_rect, void *user) {
    yamd_an_overlay *ov = (yamd_an_overlay *)user;
    int i;
    if (!ctx || !ov) return;
    ov->view_rect[0] = view_rect.x;
    ov->view_rect[1] = view_rect.y;
    ov->view_rect[2] = view_rect.w;
    ov->view_rect[3] = view_rect.h;
    ov->image_rect[0] = image_rect.x;
    ov->image_rect[1] = image_rect.y;
    ov->image_rect[2] = image_rect.w;
    ov->image_rect[3] = image_rect.h;
    ov->paint_calls++;

    if (ov->doc) {
        for (i = 0; i < ov->doc->count; i++) {
            const yamd_an_item *it = &ov->doc->items[i];
            yamd_an_paint_item(ctx, it, image_rect, ov->logical_w, ov->logical_h,
                               it->id == ov->selected_id, it->id == ov->erase_hover_id);
        }
    }

    if (ov->drafting) {
        yamd_an_item tmp;
        memset(&tmp, 0, sizeof tmp);
        tmp.kind = YAMD_AN_KIND_STROKE;
        tmp.r = ov->style_r;
        tmp.g = ov->style_g;
        tmp.b = ov->style_b;
        tmp.a = 255;
        tmp.width = ov->style_width > 0.0f ? ov->style_width : YAMD_AN_LINE_MEDIUM;
        tmp.highlighter = ov->style_highlighter;
        if ((ov->tool == YAMD_AN_TOOL_BRUSH || ov->tool == YAMD_AN_TOOL_HIGHLIGHTER) &&
            ov->draft_pts && ov->draft_n > 0) {
            tmp.pts = (float *)ov->draft_pts;
            tmp.npts = ov->draft_n;
            yamd_an_paint_item(ctx, &tmp, image_rect, ov->logical_w, ov->logical_h, false, false);
        } else if (ov->tool == YAMD_AN_TOOL_RECT || ov->tool == YAMD_AN_TOOL_ELLIPSE ||
                   ov->tool == YAMD_AN_TOOL_ARROW) {
            tmp.kind = ov->tool == YAMD_AN_TOOL_RECT ? YAMD_AN_KIND_RECT
                        : ov->tool == YAMD_AN_TOOL_ELLIPSE ? YAMD_AN_KIND_ELLIPSE
                                                          : YAMD_AN_KIND_ARROW;
            tmp.x0 = ov->draft_x0;
            tmp.y0 = ov->draft_y0;
            tmp.x1 = ov->draft_x1;
            tmp.y1 = ov->draft_y1;
            yamd_an_paint_item(ctx, &tmp, image_rect, ov->logical_w, ov->logical_h, false, false);
        }
    }

    if (ov->tool == YAMD_AN_TOOL_LASER || ov->laser_count > 0)
        paint_laser(ctx, ov, image_rect, ov->logical_w, ov->logical_h);
}

int yamd_an_export_png(const yamd_an_doc *doc, const unsigned char *base_rgba,
                       int base_w, int base_h, int lw, int lh, const char *path,
                       char *err, size_t err_cap) {
    yamd_ui *off = NULL;
    yamd_ui_image bt = YAMD_UI_IMAGE_NONE;
    const cui_draw_data *dd = NULL;
    unsigned char *rgba = NULL, *png = NULL;
    size_t png_len = 0;
    int wpx = 0, hpx = 0, ok = 0, i;
    cui_ctx *ctx;
    cui_rect img_rect;

    if (err && err_cap > 0) err[0] = '\0';
    if (!doc || !base_rgba || base_w <= 0 || base_h <= 0 || lw <= 0 || lh <= 0 || !path || !path[0]) {
        an_err(err, err_cap, "invalid export arguments");
        return 0;
    }
    if ((double)lw * (double)lh * 4.0 > 64000000.0) {
        an_err(err, err_cap, "export size exceeds limit");
        return 0;
    }

    off = yamd_ui_create(lw, lh, 2.0f);
    if (!off) {
        an_err(err, err_cap, "cannot create offscreen context");
        return 0;
    }
    bt = yamd_ui_image_create(off, base_w, base_h, base_rgba);
    if (bt == YAMD_UI_IMAGE_NONE) {
        yamd_ui_destroy(off);
        an_err(err, err_cap, "cannot create base texture");
        return 0;
    }

    ctx = yamd_ui_ctx(off);
    yamd_ui_begin(off, 1.0f / 60.0f);
    yamd_ui_image_paint(off, bt, 0.0f, 0.0f, (float)lw, (float)lh);
    img_rect = (cui_rect){ 0.0f, 0.0f, (float)lw, (float)lh };
    for (i = 0; i < doc->count; i++)
        yamd_an_paint_item(ctx, &doc->items[i], img_rect, (float)lw, (float)lh, false, false);
    yamd_ui_end(off);

    dd = cui_get_draw_data(ctx);
    wpx = (dd && dd->width_px > 0) ? dd->width_px : lw * 2;
    hpx = (dd && dd->height_px > 0) ? dd->height_px : lh * 2;
    rgba = (unsigned char *)malloc((size_t)wpx * (size_t)hpx * 4u);
    if (!rgba) {
        an_err(err, err_cap, "out of memory");
        goto done;
    }
    yamd_ui_render(off, rgba, wpx, hpx);
    if (yamd_png_encode(rgba, (uint32_t)wpx, (uint32_t)hpx, 90, &png, &png_len) != 0 || !png) {
        an_err(err, err_cap, "PNG encoding failed");
        goto done;
    }
    ok = yamd_image_write_file(path, png, png_len, err, err_cap);

done:
    free(rgba);
    free(png);
    yamd_ui_image_destroy(off, bt);
    yamd_ui_destroy(off);
    return ok;
}
