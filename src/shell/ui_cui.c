#include "shell/ui_cui.h"

#include <cui/cui_render.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define YAMD_UI_MAX_EVENTS 256
#define YAMD_UI_MAX_RUNS 512

typedef struct yamd_ui_queued {
    yamd_ui_event ev;
    char *text;          /* owned copy, freed after dispatch */
} yamd_ui_queued;

struct yamd_ui {
    cui_ctx *ctx;
    cui_sw_renderer *sw;   /* owned when headless */
    cui_app *app;          /* borrowed when in a window */
    int width, height;
    float scale;

    yamd_ui_queued queue[YAMD_UI_MAX_EVENTS];
    int queue_count, queue_head;

    yamd_ui_text_run runs[YAMD_UI_MAX_RUNS];
    int run_count;
    /* per-frame arena for the text the runs point at */
    char *run_text;
    size_t run_text_used, run_text_cap;

    cui_font document_font;
    char cjk_path[512];
};

/* Adapter contexts, so a paint callback that receives only cui_ctx can find
 * the recorder. The count stays tiny: one per window or test context. */
#define YAMD_UI_MAX_CONTEXTS 16
static yamd_ui *g_contexts[YAMD_UI_MAX_CONTEXTS];

static void register_context(yamd_ui *ui) {
    int i;
    for (i = 0; i < YAMD_UI_MAX_CONTEXTS; i++) {
        if (!g_contexts[i]) { g_contexts[i] = ui; return; }
    }
}

static void unregister_context(yamd_ui *ui) {
    int i;
    for (i = 0; i < YAMD_UI_MAX_CONTEXTS; i++)
        if (g_contexts[i] == ui) g_contexts[i] = NULL;
}

yamd_ui *yamd_ui_from_ctx(cui_ctx *ctx) {
    int i;
    for (i = 0; i < YAMD_UI_MAX_CONTEXTS; i++)
        if (g_contexts[i] && g_contexts[i]->ctx == ctx) return g_contexts[i];
    return NULL;
}

/* ---- fonts ---- */

/* The CJK font this platform usually has. V4 in docs/06 asks for the system's
 * Chinese font; these are the ones Windows and macOS/Linux name it. */
static const char *const k_cjk_candidates[] = {
#if defined(_WIN32)
    "C:\\Windows\\Fonts\\msyh.ttc",
    "C:\\Windows\\Fonts\\msyh.ttf",
    "C:\\Windows\\Fonts\\msyhl.ttc",
    "C:\\Windows\\Fonts\\simsun.ttc",
    "C:\\Windows\\Fonts\\simhei.ttf",
#elif defined(__APPLE__)
    "/System/Library/Fonts/PingFang.ttc",
    "/System/Library/Fonts/Hiragino Sans GB.ttc",
#else
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
#endif
    NULL
};

static int file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static void load_fonts(yamd_ui *ui) {
    int i;
    ui->document_font = CUI_FONT_BODY;
    ui->cjk_path[0] = '\0';
    for (i = 0; k_cjk_candidates[i]; i++) {
        cui_font f;
        if (!file_exists(k_cjk_candidates[i])) continue;
        f = cui_font_load_file(ui->ctx, k_cjk_candidates[i]);
        if (f < 0) continue;
        cui_font_add_fallback(ui->ctx, CUI_FONT_BODY, f);
        cui_font_add_fallback(ui->ctx, CUI_FONT_MEDIUM, f);
        snprintf(ui->cjk_path, sizeof ui->cjk_path, "%s", k_cjk_candidates[i]);
        break;
    }
}

cui_font yamd_ui_document_font(yamd_ui *ui) { return ui->document_font; }
const char *yamd_ui_cjk_font_path(yamd_ui *ui) { return ui->cjk_path[0] ? ui->cjk_path : NULL; }

/* ---- creation ---- */

yamd_ui *yamd_ui_create(int width, int height, float scale) {
    yamd_ui *ui = (yamd_ui *)calloc(1, sizeof *ui);
    if (!ui) return NULL;
    ui->width = width;
    ui->height = height;
    ui->scale = scale > 0 ? scale : 1.0f;
    ui->sw = cui_sw_create();
    if (!ui->sw) { free(ui); return NULL; }
    ui->ctx = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(ui->sw) });
    if (!ui->ctx) { cui_sw_destroy(ui->sw); free(ui); return NULL; }
    cui_set_viewport(ui->ctx, (float)width, (float)height, ui->scale);
    /* Deterministic: animations snap, so a test that runs three frames sees
     * the final geometry (docs/06 §6.2.5 "确定"). */
    cui_set_reduced_motion(ui->ctx, true);
    load_fonts(ui);
    register_context(ui);
    return ui;
}

yamd_ui *yamd_ui_create_in_app(cui_app *app) {
    yamd_ui *ui;
    cui_ctx *ctx;
    if (!app) return NULL;
    ctx = cui_app_ui(app);
    if (!ctx) return NULL;
    ui = (yamd_ui *)calloc(1, sizeof *ui);
    if (!ui) return NULL;
    ui->ctx = ctx;
    ui->app = app;
    ui->width = 1080;
    ui->height = 720;
    ui->scale = 1.0f;
    load_fonts(ui);
    register_context(ui);
    return ui;
}

void yamd_ui_destroy(yamd_ui *ui) {
    int i;
    if (!ui) return;
    unregister_context(ui);
    for (i = 0; i < ui->queue_count; i++) free(ui->queue[i].text);
    free(ui->run_text);
    if (ui->app) {
        /* the window owns its context */
    } else {
        if (ui->ctx) cui_destroy(ui->ctx);
        if (ui->sw) cui_sw_destroy(ui->sw);
    }
    free(ui);
}

yamd_ui *yamd_ui_create_for_ctx(cui_ctx *ctx) {
    yamd_ui *ui;
    if (!ctx) return NULL;
    ui = (yamd_ui *)calloc(1, sizeof *ui);
    if (!ui) return NULL;
    ui->ctx = ctx;
    ui->app = (cui_app *)1;   /* the window owns the context; do not destroy it */
    ui->width = 1080;
    ui->height = 720;
    ui->scale = 1.0f;
    load_fonts(ui);
    register_context(ui);
    return ui;
}

cui_ctx *yamd_ui_ctx(yamd_ui *ui) { return ui->ctx; }

void yamd_ui_set_dark(yamd_ui *ui, int dark) {
    cui_set_theme(ui->ctx, dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
}

/* ---- frames ---- */

void yamd_ui_begin(yamd_ui *ui, float dt) {
    ui->run_count = 0;
    ui->run_text_used = 0;
    cui_begin_frame(ui->ctx, dt > 0 ? dt : 1.0f / 60.0f);
}

void yamd_ui_end(yamd_ui *ui) {
    cui_end_frame(ui->ctx);
}

/* ---- events ---- */

static yamd_ui_queued *next_slot(yamd_ui *ui) {
    if (ui->queue_count >= YAMD_UI_MAX_EVENTS) return NULL;
    return &ui->queue[ui->queue_count++];
}

static void set_mods(yamd_ui_event *ev, int ctrl, int shift, int alt) {
    ev->ctrl = ctrl;
    ev->shift = shift;
    ev->alt = alt;
}

void yamd_ui_push_key(yamd_ui *ui, yamd_ui_key key, int ctrl, int shift, int alt) {
    yamd_ui_queued *q = next_slot(ui);
    if (!q) return;
    memset(&q->ev, 0, sizeof q->ev);
    q->ev.kind = YAMD_UI_EVENT_KEY;
    q->ev.key = key;
    set_mods(&q->ev, ctrl, shift, alt);
    q->text = NULL;
}

void yamd_ui_push_text(yamd_ui *ui, const char *utf8) {
    size_t len;
    yamd_ui_queued *q = next_slot(ui);
    if (!q) return;
    len = strlen(utf8);
    memset(&q->ev, 0, sizeof q->ev);
    q->ev.kind = YAMD_UI_EVENT_TEXT;
    q->text = (char *)malloc(len + 1);
    if (!q->text) return;
    memcpy(q->text, utf8, len + 1);
    q->ev.text = q->text;
    q->ev.text_len = len;
}

void yamd_ui_push_mouse(yamd_ui *ui, int kind, float x, float y) {
    yamd_ui_queued *q = next_slot(ui);
    if (!q) return;
    memset(&q->ev, 0, sizeof q->ev);
    q->ev.kind = kind;
    q->ev.x = x;
    q->ev.y = y;
    q->text = NULL;
    if (kind == YAMD_UI_EVENT_MOUSE_DOWN) cui_input_mouse_move(ui->ctx, x, y);
    if (kind == YAMD_UI_EVENT_MOUSE_DOWN) cui_input_mouse_button(ui->ctx, CUI_MOUSE_LEFT, true);
    if (kind == YAMD_UI_EVENT_MOUSE_UP) cui_input_mouse_button(ui->ctx, CUI_MOUSE_LEFT, false);
    if (kind == YAMD_UI_EVENT_MOUSE_MOVE) cui_input_mouse_move(ui->ctx, x, y);
}

/* The wheel goes into the queue and nowhere else at this point: CUI sees it in
 * `forward_to_cui` only when the canvas declines it. Injecting here as well
 * would deliver one notch twice whenever the event fell through - the canvas
 * scrolls nothing and the widget beside it scrolls twice. */
void yamd_ui_push_scroll(yamd_ui *ui, float x, float y, float dx, float dy) {
    yamd_ui_queued *q = next_slot(ui);
    if (!q) return;
    memset(&q->ev, 0, sizeof q->ev);
    q->ev.kind = YAMD_UI_EVENT_SCROLL;
    q->ev.x = x;
    q->ev.y = y;
    q->ev.dx = dx;
    q->ev.dy = dy;
    q->text = NULL;
}

void yamd_ui_push_event(yamd_ui *ui, const yamd_ui_event *ev) {
    yamd_ui_queued *q = next_slot(ui);
    if (!q) return;
    q->ev = *ev;
    q->text = NULL;
    if (ev->text) {
        size_t len = ev->text_len ? ev->text_len : strlen(ev->text);
        q->text = (char *)malloc(len + 1);
        if (q->text) {
            memcpy(q->text, ev->text, len);
            q->text[len] = '\0';
            q->ev.text = q->text;
            q->ev.text_len = len;
        }
    }
}

int yamd_ui_pending_events(const yamd_ui *ui) {
    return ui->queue_count - ui->queue_head;
}

static cui_key to_cui_key(yamd_ui_key key) {
    switch (key) {
    case YAMD_UI_KEY_BACKSPACE: return CUI_KEY_BACKSPACE;
    case YAMD_UI_KEY_ENTER: return CUI_KEY_ENTER;
    case YAMD_UI_KEY_TAB: return CUI_KEY_TAB;
    case YAMD_UI_KEY_LEFT: return CUI_KEY_LEFT;
    case YAMD_UI_KEY_RIGHT: return CUI_KEY_RIGHT;
    case YAMD_UI_KEY_UP: return CUI_KEY_UP;
    case YAMD_UI_KEY_DOWN: return CUI_KEY_DOWN;
    case YAMD_UI_KEY_HOME: return CUI_KEY_HOME;
    case YAMD_UI_KEY_END: return CUI_KEY_END;
    case YAMD_UI_KEY_ESCAPE: return CUI_KEY_ESCAPE;
    case YAMD_UI_KEY_S: return CUI_KEY_S;
    default: return CUI_KEY_NONE;
    }
}

/* Forwards an unhandled event to CUI, so menus, scroll areas and text fields
 * the shell builds keep working beside the editor. */
static void forward_to_cui(yamd_ui *ui, const yamd_ui_event *ev) {
    int mods = 0;
    if (ev->ctrl) mods |= CUI_MOD_CTRL;
    if (ev->shift) mods |= CUI_MOD_SHIFT;
    if (ev->alt) mods |= CUI_MOD_ALT;
    switch (ev->kind) {
    case YAMD_UI_EVENT_KEY: {
        cui_key k = to_cui_key((yamd_ui_key)ev->key);
        if (k != CUI_KEY_NONE) {
            cui_input_key(ui->ctx, k, true, mods);
            cui_input_key(ui->ctx, k, false, mods);
        }
        break;
    }
    case YAMD_UI_EVENT_TEXT:
        if (ev->text) cui_input_text(ui->ctx, ev->text);
        break;
    case YAMD_UI_EVENT_SCROLL:
        /* Same unit and the same sign as the event: lines, positive up. */
        cui_input_scroll(ui->ctx, ev->dx, ev->dy);
        break;
    default:
        break;
    }
}

void yamd_ui_dispatch(yamd_ui *ui, yamd_ui_route_fn route, void *user) {
    while (ui->queue_head < ui->queue_count) {
        yamd_ui_queued *q = &ui->queue[ui->queue_head++];
        int handled = route ? route(user, &q->ev) : 0;
        if (!handled) forward_to_cui(ui, &q->ev);
        free(q->text);
        q->text = NULL;
    }
    ui->queue_count = 0;
    ui->queue_head = 0;
}

/* ---- recorded text runs ---- */

static char *run_text_alloc(yamd_ui *ui, const char *text, size_t len) {
    char *out;
    if (ui->run_text_used + len + 1 > ui->run_text_cap) {
        size_t cap = ui->run_text_cap ? ui->run_text_cap * 2 : 8192;
        char *bigger;
        while (cap < ui->run_text_used + len + 1) cap *= 2;
        bigger = (char *)realloc(ui->run_text, cap);
        if (!bigger) return NULL;
        ui->run_text = bigger;
        ui->run_text_cap = cap;
    }
    out = ui->run_text + ui->run_text_used;
    memcpy(out, text, len);
    out[len] = '\0';
    ui->run_text_used += len + 1;
    return out;
}

void yamd_ui_record_text(yamd_ui *ui, const char *text, size_t len, float x, float y, float size) {
    yamd_ui_text_run *run;
    char *copy;
    if (ui->run_count >= YAMD_UI_MAX_RUNS || len == 0) return;
    copy = run_text_alloc(ui, text, len);
    if (!copy) return;
    run = &ui->runs[ui->run_count++];
    run->text = copy;
    run->x = x;
    run->y = y;
    run->size = size;
    run->is_bold = 0;
}

const yamd_ui_text_run *yamd_ui_text_runs(const yamd_ui *ui, int *count) {
    if (count) *count = ui->run_count;
    return ui->runs;
}

int yamd_ui_drew_text(const yamd_ui *ui, const char *needle) {
    int i;
    if (!needle || !needle[0]) return 0;
    for (i = 0; i < ui->run_count; i++)
        if (strstr(ui->runs[i].text, needle)) return 1;
    return 0;
}

/* ---- pixels ---- */

void yamd_ui_render(yamd_ui *ui, unsigned char *rgba, int width, int height) {
    const cui_draw_data *dd = cui_get_draw_data(ui->ctx);
    if (!dd || !ui->sw) return;
    cui_sw_render(ui->sw, dd, rgba, width, height, width * 4, CUI_SW_RGBA);
}

int yamd_ui_write_png(yamd_ui *ui, const char *path) {
    const cui_draw_data *dd = cui_get_draw_data(ui->ctx);
    unsigned char *px;
    int w, h, ok;
    if (!dd) return 0;
    w = dd->width_px;
    h = dd->height_px;
    if (w <= 0 || h <= 0) return 0;
    px = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    if (!px) return 0;
    cui_sw_render(ui->sw, dd, px, w, h, w * 4, CUI_SW_RGBA);
    ok = cui_write_png(path, px, w, h, w * 4);
    free(px);
    return ok;
}

/* ---- pictures ---- */

yamd_ui_image yamd_ui_image_create(yamd_ui *ui, int width, int height, const void *rgba) {
    cui_texture tex;
    if (!ui || width <= 0 || height <= 0 || !rgba) return YAMD_UI_IMAGE_NONE;
    tex = cui_image_create(ui->ctx, width, height, rgba);
    return (yamd_ui_image)tex;
}

void yamd_ui_image_update(yamd_ui *ui, yamd_ui_image image, int width, int height,
                          const void *rgba) {
    if (!ui || !image || width <= 0 || height <= 0 || !rgba) return;
    cui_image_update(ui->ctx, (cui_texture)image, 0, 0, width, height, rgba, width * 4);
}

void yamd_ui_image_paint(yamd_ui *ui, yamd_ui_image image, float x, float y, float width,
                         float height) {
    cui_rect r, uv;
    if (!ui || !image || !(width > 0.0f) || !(height > 0.0f)) return;
    /* The uv is normalised, not in texels: the software renderer multiplies it
     * by the texture's own size. An all-zero tint means "draw as it is" - the
     * adapter's colour resolution turns it into white. */
    r = (cui_rect){ x, y, width, height };
    uv = (cui_rect){ 0.0f, 0.0f, 1.0f, 1.0f };
    cui_draw_image(ui->ctx, (cui_texture)image, r, uv, CUI_CORNERS(0.0f),
                   (cui_color){ 0, 0, 0, 0 });
}

void yamd_ui_image_destroy(yamd_ui *ui, yamd_ui_image image) {
    if (!ui || !image) return;
    cui_image_destroy(ui->ctx, (cui_texture)image);
}

float yamd_ui_scale(yamd_ui *ui) { return ui && ui->scale > 0.0f ? ui->scale : 1.0f; }
