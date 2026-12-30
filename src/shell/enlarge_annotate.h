/* Vector annotations for the enlarged preview dialog.
 *
 * Coordinates are stored in logical points in the viewer's content space
 * (0..logical_w, 0..logical_h). Screen mapping always goes through the
 * painted `image_rect` of the current frame so strokes stay glued to the
 * picture while zoom/pan springs settle. Nothing here ever writes the
 * Markdown source file; the cache only lives in memory for this app run.
 */
#ifndef YAMD_SHELL_ENLARGE_ANNOTATE_H
#define YAMD_SHELL_ENLARGE_ANNOTATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cui/cui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum yamd_an_tool {
    YAMD_AN_TOOL_SELECT = 0,
    YAMD_AN_TOOL_BRUSH,
    YAMD_AN_TOOL_HIGHLIGHTER,
    YAMD_AN_TOOL_RECT,
    YAMD_AN_TOOL_ELLIPSE,
    YAMD_AN_TOOL_ARROW,
    YAMD_AN_TOOL_TEXT,
    YAMD_AN_TOOL_ERASER,
    YAMD_AN_TOOL_LASER,
    YAMD_AN_TOOL_COUNT
} yamd_an_tool;

typedef enum yamd_an_kind {
    YAMD_AN_KIND_STROKE = 1, /* freehand polyline (brush or highlighter) */
    YAMD_AN_KIND_RECT,
    YAMD_AN_KIND_ELLIPSE,
    YAMD_AN_KIND_ARROW,
    YAMD_AN_KIND_TEXT
} yamd_an_kind;

enum {
    YAMD_AN_UNDO_MAX = 200,
    YAMD_AN_CACHE_MAX = 64,
    YAMD_AN_LASER_MAX = 256,
    YAMD_AN_TEXT_MIN_W = 12
};

#define YAMD_AN_HIGHLIGHTER_ALPHA 77 /* ~30% opacity */
#define YAMD_AN_LASER_FADE_SEC 0.65
#define YAMD_AN_LINE_THIN 2.0f
#define YAMD_AN_LINE_MEDIUM 3.5f
#define YAMD_AN_LINE_THICK 6.0f
#define YAMD_AN_FONT_SIZE 16.0f
#define YAMD_AN_LINE_HEIGHT_MUL 1.45f

typedef struct yamd_an_item {
    int kind;              /* YAMD_AN_KIND_* */
    bool highlighter;      /* freehand stroke uses translucent highlighter style */
    uint8_t r, g, b, a;
    float width;           /* base logical stroke width (2 / 3.5 / 6) */
    float font_size;       /* logical point size for YAMD_AN_KIND_TEXT */
    float x0, y0, x1, y1;  /* shape endpoints, or text top-left anchor (x0, y0) */
    float *pts;            /* stroke polyline (x, y pairs) */
    int npts;              /* number of stroke points */
    char *text;            /* UTF-8 for YAMD_AN_KIND_TEXT */
    uint64_t id;           /* unique within a yamd_an_doc (0 for templates) */
} yamd_an_item;

typedef enum yamd_an_cmd_kind {
    YAMD_AN_CMD_ADD = 1,
    YAMD_AN_CMD_REMOVE,
    YAMD_AN_CMD_CLEAR,
    YAMD_AN_CMD_MOVE
} yamd_an_cmd_kind;

typedef struct yamd_an_cmd {
    int kind;                  /* YAMD_AN_CMD_* */
    uint64_t item_id;          /* id for ADD/MOVE */
    yamd_an_item *items;       /* owned item structs (1 slot for ADD, N for REMOVE/CLEAR) */
    int *indices;              /* original indices (REMOVE/CLEAR) or ADD index */
    int count;                 /* number of items */
    float dx, dy;              /* MOVE delta */
} yamd_an_cmd;

typedef struct yamd_an_doc {
    yamd_an_item *items;
    int count, cap;
    yamd_an_cmd undo[YAMD_AN_UNDO_MAX];
    int undo_count;
    yamd_an_cmd redo[YAMD_AN_UNDO_MAX];
    int redo_count;
    uint64_t next_id;
    /* One eraser drag is one undo step: deletions accumulate here until end. */
    yamd_an_item *pend;
    int *pend_idx;
    int pend_count, pend_cap;
    bool batching;
} yamd_an_doc;

/* ------------------------------------------------------------------------ */
/* Item lifecycle and geometry                                              */
/* ------------------------------------------------------------------------ */

void yamd_an_item_init(yamd_an_item *it);
void yamd_an_item_free(yamd_an_item *it);
int yamd_an_item_copy(yamd_an_item *dst, const yamd_an_item *src); /* 0 ok, -1 oom */
float yamd_an_item_width(const yamd_an_item *it);                  /* highlighter boost */
uint8_t yamd_an_item_alpha(const yamd_an_item *it);
void yamd_an_item_bounds(const yamd_an_item *it, float *bx0, float *by0, float *bx1, float *by1);
void yamd_an_item_translate(yamd_an_item *it, float dx, float dy);
void yamd_an_text_size(const char *text, float font_size, float *w, float *h);
int yamd_an_hit_item(const yamd_an_item *it, float lx, float ly, float tol_logical);
int yamd_an_hit_test(const yamd_an_doc *doc, float lx, float ly, float tol_logical,
                     uint64_t *hit_id); /* topmost hit, returns 1 when found */

/* Arrowhead geometry (logical coords), pure for tests. */
void yamd_an_arrow_head(float x0, float y0, float x1, float y1, float width,
                        float *p1x, float *p1y, float *p2x, float *p2y, float *len);

/* Logical <-> screen mapping using the painted image rectangle. */
void yamd_an_to_screen(cui_rect image_rect, float lw, float lh, float lx, float ly,
                       float *sx, float *sy);
void yamd_an_to_logical(cui_rect image_rect, float lw, float lh, float sx, float sy,
                        float *lx, float *ly);

/* Palette: 8 high-contrast colors, index 0 is default red #EF4444. */
uint8_t yamd_an_palette_rgba(int index, int channel); /* channel 0..2 = r,g,b */
cui_color yamd_an_palette_color(int index);           /* a=255, for CUI color picker presets */
float yamd_an_width_step(int index);                  /* 0,1,2 -> 2, 3.5, 6 */

/* Pure shortcut/Esc rules so headless tests pin the contract directly.
 * Returns YAMD_AN_TOOL_COUNT when key is not a tool shortcut. */
int yamd_an_key_to_tool(int key, int mods, bool text_focused);
/* 0 = none, 1 = zoom in, -1 = zoom out, 2 = fit (0 key), 3 = 100% (1 key). */
int yamd_an_key_to_zoom(int key, int mods, bool text_focused);

typedef enum yamd_an_esc_action {
    YAMD_AN_ESC_CANCEL_EDIT = 1, /* cancel active stroke or text input */
    YAMD_AN_ESC_EXIT_PRESENT,    /* leave fullscreen presentation mode */
    YAMD_AN_ESC_TO_SELECT,       /* switch back to select/pan tool */
    YAMD_AN_ESC_CLEAR_SELECTION, /* deselect selected item */
    YAMD_AN_ESC_CLOSE            /* close the enlarged dialog */
} yamd_an_esc_action;

int yamd_an_escape_action(bool text_editing, bool drafting, bool present,
                          int tool, bool has_selected);

/* ------------------------------------------------------------------------ */
/* Document with undo/redo                                                  */
/* ------------------------------------------------------------------------ */

void yamd_an_doc_init(yamd_an_doc *doc);
void yamd_an_doc_free(yamd_an_doc *doc);
yamd_an_item *yamd_an_doc_find(yamd_an_doc *doc, uint64_t id);
const yamd_an_item *yamd_an_doc_find_const(const yamd_an_doc *doc, uint64_t id);
uint64_t yamd_an_doc_add(yamd_an_doc *doc, const yamd_an_item *item); /* 0 on OOM */
int yamd_an_doc_remove(yamd_an_doc *doc, uint64_t id);                /* 1 removed, 0 missing */
void yamd_an_doc_move(yamd_an_doc *doc, uint64_t id, float dx, float dy); /* live drag */
int yamd_an_doc_commit_move(yamd_an_doc *doc, uint64_t id, float dx, float dy); /* undo entry */
void yamd_an_doc_begin_batch(yamd_an_doc *doc);
int yamd_an_doc_erase_at(yamd_an_doc *doc, float lx, float ly, float tol_logical);
int yamd_an_doc_end_batch(yamd_an_doc *doc); /* returns number removed in this batch */
int yamd_an_doc_clear(yamd_an_doc *doc);     /* 1 cleared, 0 already empty */
int yamd_an_doc_undo(yamd_an_doc *doc);
int yamd_an_doc_redo(yamd_an_doc *doc);
int yamd_an_can_undo(const yamd_an_doc *doc);
int yamd_an_can_redo(const yamd_an_doc *doc);

/* ------------------------------------------------------------------------ */
/* Session-only cache (方案 B): keyed by doc key + kind + key_index         */
/* ------------------------------------------------------------------------ */

typedef struct yamd_an_cache_entry {
    char *doc_key;       /* file path, or "#tab:<id>" for unsaved tabs */
    int kind;            /* YAMD_ENLARGE_* (1=image, 2=table, 3=code, 4=diagram) */
    long long key_index; /* block_index for blocks, src_start for images */
    size_t src_end;      /* block/image byte end for extra precision */
    yamd_an_doc *an;     /* heap-allocated so pointer stays stable */
    unsigned last_used;
} yamd_an_cache_entry;

typedef struct yamd_an_cache {
    yamd_an_cache_entry *entries;
    int count, cap;
    unsigned tick;
} yamd_an_cache;

void yamd_an_cache_init(yamd_an_cache *cache);
void yamd_an_cache_free(yamd_an_cache *cache);
yamd_an_doc *yamd_an_cache_attach(yamd_an_cache *cache, const char *doc_key, int kind,
                                  long long key_index, size_t src_end);
/* Returns cached item count without creating an entry, or -1 if absent. */
int yamd_an_cache_item_count(const yamd_an_cache *cache, const char *doc_key, int kind,
                             long long key_index);
int yamd_an_cache_size(const yamd_an_cache *cache);

/* ------------------------------------------------------------------------ */
/* Vector drawing (shared by on-screen overlay and PNG export) and export    */
/* ------------------------------------------------------------------------ */

void yamd_an_paint_item(cui_ctx *ctx, const yamd_an_item *it, cui_rect image_rect,
                        float lw, float lh, bool selected, bool erase_hover);

typedef struct yamd_an_laser_point {
    float lx, ly;
    double t;
} yamd_an_laser_point;

typedef struct yamd_an_overlay {
    const yamd_an_doc *doc;
    float logical_w, logical_h;
    uint64_t selected_id;
    uint64_t erase_hover_id;
    int tool;
    bool drafting;
    float draft_x0, draft_y0, draft_x1, draft_y1; /* active shape endpoints */
    const float *draft_pts;                       /* in-progress polyline */
    int draft_n;
    uint8_t style_r, style_g, style_b;
    float style_width;
    bool style_highlighter;
    yamd_an_laser_point laser[YAMD_AN_LASER_MAX];
    int laser_head;   /* ring buffer next write slot */
    int laser_count;  /* valid entries, <= YAMD_AN_LASER_MAX */
    float view_rect[4];
    float image_rect[4];
    int paint_calls;
} yamd_an_overlay;

void yamd_an_overlay_reset(yamd_an_overlay *ov);
void yamd_an_laser_push(yamd_an_overlay *ov, float lx, float ly, double now_sec);
void yamd_an_laser_clear(yamd_an_overlay *ov);
void yamd_an_viewer_overlay(cui_ctx *ctx, cui_rect view_rect, cui_rect image_rect, void *user);

/* Renders base image (RGBA8, base_w x base_h) stretched to lw x lh logical
 * points at 2x pixel density and composites vector annotations on top.
 * Encodes with yamd_png_encode and writes `path`. Returns 1 on success, 0 on
 * failure (fills `err` when non-NULL and err_cap > 0). Never touches `.md`. */
int yamd_an_export_png(const yamd_an_doc *doc, const unsigned char *base_rgba,
                       int base_w, int base_h, int lw, int lh, const char *path,
                       char *err, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_SHELL_ENLARGE_ANNOTATE_H */
