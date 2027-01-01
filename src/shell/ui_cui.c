#include "shell/ui_cui.h"
#include "service/clipboard_html.h"
#include "service/i18n.h"
#include "support/path.h"

#include <cui/cui_app.h>
#include <cui/cui_render.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <imm.h>
#else
#  include <fcntl.h>
#  include <sys/mman.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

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
    int fullscreen;
    int always_on_top;
    unsigned present_serial;
    int width, height;
    float scale;

    yamd_ui_key_filter_fn key_filter;
    void *key_filter_user;
    yamd_ui_modal_key_fn modal_key_hook;
    void *modal_key_hook_user;
    int ime_detached;
#if defined(_WIN32)
    HIMC saved_himc;
#endif
    yamd_ui_queued queue[YAMD_UI_MAX_EVENTS];
    int queue_count, queue_head;

    /* Window input capture (see yamd_ui_capture_keys). */
    uint32_t key_canvas;   /* the canvas keys go to; 0 = capture nothing */
    uint32_t wheel_id;     /* the wheel region's id; 0 until first asked for */
    int injecting;         /* a declined event is on its way back to CUI */

    yamd_ui_text_run runs[YAMD_UI_MAX_RUNS];
    int run_count;
    /* Bars drawn with `yamd_ui_record_rect`: the caret today, the selection
     * when there is one. Same purpose as the runs - what a frame put on the
     * screen, without reading pixels. */
    yamd_ui_rect_run rects[YAMD_UI_MAX_RUNS];
    int rect_count;
    /* per-frame arena for the text the runs point at */
    char *run_text;
    size_t run_text_used, run_text_cap;

    cui_font document_font;
    char cjk_path[512];
    void *cjk_map;          /* borrowed OS file mapping behind CUI's CJK font */
    size_t cjk_map_size;
    char korean_path[512];
    void *korean_map;       /* separate mapping: CJK's mapping stays alive */
    size_t korean_map_size;
    /* The clipboard of a headless context, which has no platform hooks. */
    char *clipboard;
    /* Rich clipboard formats cached for headless contexts (and as a fallback on
     * Windows when the system clipboard cannot be opened transiently). */
    char *clipboard_html;
    char *clipboard_rtf;
    /* Last URL a link asked to open; headless tests read it back. */
    char opened_url[512];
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

int yamd_ui_is_registered(yamd_ui *ui) {
    int i;
    if (!ui) return 0;
    for (i = 0; i < YAMD_UI_MAX_CONTEXTS; i++)
        if (g_contexts[i] == ui) return 1;
    return 0;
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

static const char *const k_korean_candidates[] = {
#if defined(_WIN32)
    "C:\\Windows\\Fonts\\malgun.ttf",
    "C:\\Windows\\Fonts\\gulim.ttc",
    "C:\\Windows\\Fonts\\batang.ttc",
#elif defined(__APPLE__)
    "/System/Library/Fonts/AppleSDGothicNeo.ttc",
    "/System/Library/Fonts/Supplemental/AppleGothic.ttf",
#else
    "/usr/share/fonts/truetype/nanum/NanumGothic.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
#endif
    NULL
};

static int file_exists(const char *path) {
    FILE *f = yamd_path_fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static void unmap_font_slot(void **map, size_t *map_size) {
    if (!map || !*map) return;
#if defined(_WIN32)
    UnmapViewOfFile(*map);
#else
    munmap(*map, *map_size);
#endif
    *map = NULL;
    *map_size = 0;
}

/* CUI's cui_font_load_file keeps the whole 19 MB TTC in a private malloc block
 * and frees it on destroy. Mapping the font read-only and lending it with
 * copy=false (owned=false) lets CUI's stb_truetype read glyph outlines from
 * demand-paged OS pages instead; the mapping outlives the borrowed font. Each
 * fallback owns its own slot because CUI keeps using both fonts for the whole
 * context lifetime. */
static cui_font load_font_mapped(yamd_ui *ui, const char *path, void **slot, size_t *slot_size) {
    size_t size = 0;
    void *view = NULL;
#if defined(_WIN32)
    wchar_t *wp = NULL;
    HANDLE h, hm;
    LARGE_INTEGER fsz;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    UINT cp = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (n <= 0) { cp = CP_ACP; flags = 0; n = MultiByteToWideChar(cp, flags, path, -1, NULL, 0); }
    if (n <= 0) return -1;
    wp = (wchar_t *)malloc((size_t)n * sizeof *wp);
    if (!wp) return -1;
    if (MultiByteToWideChar(cp, flags, path, -1, wp, n) != n) { free(wp); return -1; }
    h = CreateFileW(wp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wp);
    if (h == INVALID_HANDLE_VALUE) return -1;
    if (!GetFileSizeEx(h, &fsz) || fsz.QuadPart <= 0) { CloseHandle(h); return -1; }
    hm = CreateFileMappingW(h, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!hm) { CloseHandle(h); return -1; }
    view = MapViewOfFile(hm, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(hm);
    CloseHandle(h);
    if (!view) return -1;
    size = (size_t)fsz.QuadPart;
#else
    int fd = open(path, O_RDONLY);
    struct stat st;
    if (fd < 0) return -1;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) { close(fd); return -1; }
    view = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (view == MAP_FAILED) return -1;
    size = (size_t)st.st_size;
#endif
    {
        cui_font f = cui_font_load_memory(ui->ctx, view, size, false);
        if (f < 0) {
#if defined(_WIN32)
            UnmapViewOfFile(view);
#else
            munmap(view, size);
#endif
            return -1;
        }
        unmap_font_slot(slot, slot_size);
        *slot = view;
        *slot_size = size;
        return f;
    }
}

static void load_fonts(yamd_ui *ui) {
    int i;
    ui->document_font = CUI_FONT_BODY;
    ui->cjk_path[0] = '\0';
    ui->korean_path[0] = '\0';
    for (i = 0; k_cjk_candidates[i]; i++) {
        cui_font f;
        if (!file_exists(k_cjk_candidates[i])) continue;
        f = load_font_mapped(ui, k_cjk_candidates[i], &ui->cjk_map, &ui->cjk_map_size);
        if (f < 0) continue;
        cui_font_add_fallback(ui->ctx, CUI_FONT_BODY, f);
        cui_font_add_fallback(ui->ctx, CUI_FONT_MEDIUM, f);
        snprintf(ui->cjk_path, sizeof ui->cjk_path, "%s", k_cjk_candidates[i]);
        break;
    }
    /* Chinese CJK faces (Microsoft YaHei, SimHei, Noto Sans CJK SC index 0, ...)
     * omit Hangul syllables. Load a Korean face into its own mapping and attach
     * it to every text role that UI labels, headings and source text use. */
    for (i = 0; k_korean_candidates[i]; i++) {
        cui_font f;
        if (!file_exists(k_korean_candidates[i])) continue;
        f = load_font_mapped(ui, k_korean_candidates[i], &ui->korean_map, &ui->korean_map_size);
        if (f < 0) continue;
        cui_font_add_fallback(ui->ctx, CUI_FONT_BODY, f);
        cui_font_add_fallback(ui->ctx, CUI_FONT_MEDIUM, f);
        cui_font_add_fallback(ui->ctx, CUI_FONT_DISPLAY, f);
        cui_font_add_fallback(ui->ctx, CUI_FONT_MONO, f);
        snprintf(ui->korean_path, sizeof ui->korean_path, "%s", k_korean_candidates[i]);
        break;
    }
}

cui_font yamd_ui_document_font(yamd_ui *ui) { return ui->document_font; }
const char *yamd_ui_cjk_font_path(yamd_ui *ui) { return ui->cjk_path[0] ? ui->cjk_path : NULL; }
const char *yamd_ui_korean_font_path(yamd_ui *ui) { return ui->korean_path[0] ? ui->korean_path : NULL; }

/* ---- creation ---- */

/* CUI's built-in component text (file picker buttons, tooltips, placeholders,
 * empty states, month names) goes through the same translation table as the
 * rest of the interface; the hook reads the active language every call, so a
 * language switch applies on the next frame. */
static const char *ui_text_translate(const char *english) {
    return yamd_i18n_tr(english);
}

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
    cui_set_translator(ui->ctx, ui_text_translate);
    /* Deterministic: animations snap, so a test that runs three frames sees
     * the final geometry (docs/06 §6.2.5 "确定"). */
    cui_set_reduced_motion(ui->ctx, true);
    load_fonts(ui);
    register_context(ui);
    return ui;
}

static void ui_set_viewport_fields(yamd_ui *ui, cui_ctx *ctx) {
    cui_vec2 vp = cui_viewport_size(ctx);
    float s = cui_dpi_scale(ctx);
    ui->width = vp.x > 0.0f ? (int)(vp.x + 0.5f) : 1080;
    ui->height = vp.y > 0.0f ? (int)(vp.y + 0.5f) : 720;
    ui->scale = s > 0.0f ? s : 1.0f;
}

static void load_emoji_font(yamd_ui *ui);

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
    cui_set_translator(ctx, ui_text_translate);
    ui_set_viewport_fields(ui, ctx);
    load_fonts(ui);
    load_emoji_font(ui);
    register_context(ui);
    return ui;
}

void yamd_ui_destroy(yamd_ui *ui) {
    int i;
    if (!ui) return;
    yamd_ui_set_ime_enabled(ui, 1);
    free(ui->clipboard);
    free(ui->clipboard_html);
    free(ui->clipboard_rtf);
    /* A context a window owns outlives this adapter, so the hook must not be
     * left pointing at freed memory: an event after this would call into it. */
    if (ui->key_canvas) cui_set_input_hook(ui->ctx, NULL, NULL);
    unregister_context(ui);
    for (i = 0; i < ui->queue_count; i++) free(ui->queue[i].text);
    free(ui->run_text);
    if (ui->app) {
        /* the window owns its context */
    } else {
        if (ui->ctx) cui_destroy(ui->ctx);
        if (ui->sw) cui_sw_destroy(ui->sw);
    }
    unmap_font_slot(&ui->cjk_map, &ui->cjk_map_size);
    unmap_font_slot(&ui->korean_map, &ui->korean_map_size);
    free(ui);
}

/* CUI's emoji reader understands COLR v0, sbix and CBDT. Windows 11 ships
 * Segoe UI Emoji as a COLR v1 font whose base outlines are empty, so loading
 * it yields a blank glyph for every emoji. Segoe UI Symbol has real monochrome
 * outlines for the same code points; prefer it on Windows. */
static void load_emoji_font(yamd_ui *ui) {
#if defined(_WIN32)
    char path[300];
    const char *win = getenv("WINDIR");
    if (!ui || !ui->ctx) return;
    snprintf(path, sizeof path, "%s\\Fonts\\seguisym.ttf", win ? win : "C:\\Windows");
    (void)cui_emoji_font_load_file(ui->ctx, path);
#else
    (void)ui;
#endif
}

yamd_ui *yamd_ui_create_for_ctx(cui_ctx *ctx) {
    yamd_ui *ui;
    if (!ctx) return NULL;
    ui = (yamd_ui *)calloc(1, sizeof *ui);
    if (!ui) return NULL;
    ui->ctx = ctx;
    ui->app = (cui_app *)1;   /* the window owns the context; do not destroy it */
    cui_set_translator(ctx, ui_text_translate);
    /* The window's context already carries the real viewport and the monitor's
     * DPI scale. Assuming 1.0 here rendered the document canvas at logical
     * resolution and let CUI stretch that texture to the physical pixels of a
     * 125%/150%/200% display - every glyph blurred while CUI's own source text
     * stayed crisp. */
    ui_set_viewport_fields(ui, ctx);
    load_fonts(ui);
    load_emoji_font(ui);
    register_context(ui);
    return ui;
}

cui_ctx *yamd_ui_ctx(yamd_ui *ui) { return ui->ctx; }

static char *ui_strdup_copy(const char *s) {
    char *p;
    size_t n;
    if (!s) return NULL;
    n = strlen(s);
    p = (char *)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

static void ui_set_str_field(char **field, const char *value) {
    char *copy = ui_strdup_copy(value);
    free(*field);
    *field = copy;
}

/* The window adapter can hold the real app or the sentinel 1 used when the
 * window owns the context; CUI's NULL means the running app. */
static cui_app *ui_app(const yamd_ui *ui) {
    return ui && ui->app && ui->app != (cui_app *)1 ? ui->app : NULL;
}

int yamd_ui_set_fullscreen(yamd_ui *ui, int on) {
    if (!ui) return 0;
    on = on ? 1 : 0;
    ui->fullscreen = on;
    if (ui->app) {
        /* CUI 1.6 fills the window's display on every desktop backend; its
         * title bar turns maximize into restore while fullscreen. */
        if (on) cui_app_fullscreen(ui_app(ui));
        else if (cui_app_window_state(ui_app(ui)) == CUI_WINDOW_FULLSCREEN)
            cui_app_restore(ui_app(ui));
    }
    return 1;
}

int yamd_ui_set_present_software(yamd_ui *ui, int on) {
    if (!ui) return 0;
    if (!cui_app_set_present_software(ui_app(ui), on != 0)) return 0;
    ui->present_serial++;
    return 1;
}

unsigned yamd_ui_present_serial(const yamd_ui *ui) {
    return ui ? ui->present_serial : 0;
}

int yamd_ui_pixel_size(const yamd_ui *ui, int *width, int *height) {
    cui_vec2 vp;
    float s;
    if (!ui || !ui->ctx) return 0;
    vp = cui_viewport_size(ui->ctx);
    s = cui_dpi_scale(ui->ctx);
    if (vp.x <= 0.0f || vp.y <= 0.0f || s <= 0.0f) return 0;
    if (width) *width = (int)(vp.x * s + 0.5f);
    if (height) *height = (int)(vp.y * s + 0.5f);
    return 1;
}

int yamd_ui_client_pixel_size(const yamd_ui *ui, int *width, int *height) {
#if defined(_WIN32)
    HWND hwnd;
    RECT r;
    if (!ui || !ui->app) return yamd_ui_pixel_size(ui, width, height);
    hwnd = (HWND)cui_app_native_window(ui_app(ui));
    if (!hwnd || !GetClientRect(hwnd, &r)) return 0;
    if (r.right - r.left <= 0 || r.bottom - r.top <= 0) return 0;
    if (width) *width = r.right - r.left;
    if (height) *height = r.bottom - r.top;
    return 1;
#else
    return yamd_ui_pixel_size(ui, width, height);
#endif
}

int yamd_ui_monitor_pixel_size(const yamd_ui *ui, int *width, int *height) {
#if defined(_WIN32)
    HWND hwnd;
    MONITORINFO mi;
    if (!ui || !ui->app) return 0;
    hwnd = (HWND)cui_app_native_window(ui_app(ui));
    if (!hwnd) return 0;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return 0;
    if (mi.rcMonitor.right - mi.rcMonitor.left <= 0 || mi.rcMonitor.bottom - mi.rcMonitor.top <= 0)
        return 0;
    if (width) *width = mi.rcMonitor.right - mi.rcMonitor.left;
    if (height) *height = mi.rcMonitor.bottom - mi.rcMonitor.top;
    return 1;
#else
    (void)ui;
    (void)width;
    (void)height;
    return 0;
#endif
}

int yamd_ui_set_offstage_size(yamd_ui *ui, int width, int height) {
    if (!ui) return 0;
    return cui_app_set_offstage_size(ui_app(ui), width, height) ? 1 : 0;
}

int yamd_ui_offstage_ready(const yamd_ui *ui) {
    if (!ui) return 0;
    return cui_app_offstage_ready(ui_app(ui)) ? 1 : 0;
}

int yamd_ui_offstage_pixels(const yamd_ui *ui, const void **pixels, int *width, int *height, int *stride) {
    if (!ui) return 0;
    return cui_app_offstage_pixels(ui_app(ui), pixels, width, height, stride) ? 1 : 0;
}

int yamd_ui_present_offstage(yamd_ui *ui) {
    if (!ui) return 0;
    return cui_app_present_offstage(ui_app(ui)) ? 1 : 0;
}

void yamd_ui_sync_frame(yamd_ui *ui) {
    if (!ui || !ui->app) return;
    cui_app_sync_frame(ui->app);
}

#if defined(_WIN32)
/* One cover window and DIB, kept between transitions: recreating a layered
 * window and a 3200x2000 bitmap each time costs more than the resize it hides. */
static struct {
    HWND hwnd;
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ old;
    void *bits;
    int width, height;
} yamd_cover;

#define YAMD_COVER_MIN(a, b) ((a) < (b) ? (a) : (b))
#define YAMD_COVER_MAX(a, b) ((a) > (b) ? (a) : (b))
static LRESULT CALLBACK yamd_cover_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCALCSIZE) return 0;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void yamd_cover_release(void) {
    if (yamd_cover.hwnd) {
        DestroyWindow(yamd_cover.hwnd);
        yamd_cover.hwnd = NULL;
    }
    if (yamd_cover.dc && yamd_cover.bmp) SelectObject(yamd_cover.dc, yamd_cover.old);
    if (yamd_cover.dc) {
        DeleteDC(yamd_cover.dc);
        yamd_cover.dc = NULL;
    }
    if (yamd_cover.bmp) {
        DeleteObject(yamd_cover.bmp);
        yamd_cover.bmp = NULL;
    }
    yamd_cover.bits = NULL;
    yamd_cover.width = yamd_cover.height = 0;
}

static int yamd_cover_prepare(int mw, int mh) {
    static ATOM cls;
    HDC sdc;
    BITMAPINFO bmi;
    if (mw <= 0 || mh <= 0) return 0;
    if (yamd_cover.hwnd && yamd_cover.dc && yamd_cover.width == mw && yamd_cover.height == mh) return 1;
    yamd_cover_release();
    if (!cls) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = yamd_cover_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"YamdTransitionCover";
        cls = RegisterClassExW(&wc);
        if (!cls) return 0;
    }
    sdc = GetDC(NULL);
    if (!sdc) return 0;
    memset(&bmi, 0, sizeof bmi);
    bmi.bmiHeader.biSize = sizeof bmi.bmiHeader;
    bmi.bmiHeader.biWidth = mw;
    bmi.bmiHeader.biHeight = -mh;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    yamd_cover.bmp = CreateDIBSection(sdc, &bmi, DIB_RGB_COLORS, &yamd_cover.bits, NULL, 0);
    yamd_cover.dc = yamd_cover.bmp ? CreateCompatibleDC(sdc) : NULL;
    ReleaseDC(NULL, sdc);
    if (!yamd_cover.bmp || !yamd_cover.dc) {
        yamd_cover_release();
        return 0;
    }
    yamd_cover.old = SelectObject(yamd_cover.dc, yamd_cover.bmp);
    yamd_cover.hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                                      L"YamdTransitionCover", L"", WS_POPUP, 0, 0, mw, mh,
                                      NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!yamd_cover.hwnd) {
        yamd_cover_release();
        return 0;
    }
    yamd_cover.width = mw;
    yamd_cover.height = mh;
    return 1;
}

static int yamd_cover_present(int x0, int y0) {
    POINT dst, src;
    SIZE sz;
    BLENDFUNCTION bf;
    dst.x = x0;
    dst.y = y0;
    src.x = 0;
    src.y = 0;
    sz.cx = yamd_cover.width;
    sz.cy = yamd_cover.height;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    if (!UpdateLayeredWindow(yamd_cover.hwnd, NULL, &dst, &sz, yamd_cover.dc, &src, 0, &bf, ULW_ALPHA)) return 0;
    ShowWindow(yamd_cover.hwnd, SW_SHOWNOACTIVATE);
    return 1;
}
#endif

/* Freeze the monitor on its current pixels in a click-through topmost layered
 * window for the length of a window resize. The window's own surface supplies
 * the pixels it occupies (the fast path), and only the desktop around it is
 * read from the screen. */
int yamd_ui_cover_show(yamd_ui *ui) {
#if defined(_WIN32)
    HWND owner = (ui && ui->app) ? (HWND)cui_app_native_window(ui_app(ui)) : NULL;
    MONITORINFO mi;
    RECT cr, clip;
    POINT co;
    int mw, mh, cx0, cy0, cx1, cy1, bx0, by0, bx1, by1, x0, y0;
    HDC sdc, cdc, mdc;
    uint32_t *px;
    int ok;
    if (!owner) return 0;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi)) return 0;
    if (!GetClientRect(owner, &cr)) return 0;
    mw = mi.rcMonitor.right - mi.rcMonitor.left;
    mh = mi.rcMonitor.bottom - mi.rcMonitor.top;
    if (mw <= 0 || mh <= 0 || cr.right <= 0 || cr.bottom <= 0) return 0;
    co.x = 0;
    co.y = 0;
    if (!ClientToScreen(owner, &co)) return 0;
    cx0 = co.x; cy0 = co.y; cx1 = cx0 + cr.right; cy1 = cy0 + cr.bottom;
    clip = mi.rcMonitor;
    bx0 = YAMD_COVER_MAX(cx0, clip.left);
    by0 = YAMD_COVER_MAX(cy0, clip.top);
    bx1 = YAMD_COVER_MIN(cx1, clip.right);
    by1 = YAMD_COVER_MIN(cy1, clip.bottom);
    if (!yamd_cover_prepare(mw, mh)) return 0;
    sdc = GetDC(NULL);
    cdc = GetDC(owner);
    if (!sdc || !cdc) {
        if (sdc) ReleaseDC(NULL, sdc);
        if (cdc) ReleaseDC(owner, cdc);
        return 0;
    }
    mdc = yamd_cover.dc;
    ok = 1;
    x0 = clip.left;
    y0 = clip.top;
    if (y0 < by0) ok = ok && BitBlt(mdc, 0, 0, mw, by0 - y0, sdc, x0, y0, SRCCOPY);
    if (ok && by1 < clip.bottom)
        ok = ok && BitBlt(mdc, 0, by1 - y0, mw, clip.bottom - by1, sdc, x0, by1, SRCCOPY);
    if (ok && by0 < by1) {
        if (x0 < bx0)
            ok = ok && BitBlt(mdc, 0, by0 - y0, bx0 - x0, by1 - by0, sdc, x0, by0, SRCCOPY);
        if (ok && bx1 < clip.right)
            ok = ok && BitBlt(mdc, bx1 - x0, by0 - y0, clip.right - bx1, by1 - by0, sdc, bx1, by0, SRCCOPY);
        if (ok && bx0 < bx1)
            ok = ok && BitBlt(mdc, bx0 - x0, by0 - y0, bx1 - bx0, by1 - by0,
                              cdc, bx0 - cx0, by0 - cy0, SRCCOPY);
    }
    ReleaseDC(NULL, sdc);
    ReleaseDC(owner, cdc);
    if (!ok) return 0;
    for (px = (uint32_t *)yamd_cover.bits; px < (uint32_t *)yamd_cover.bits + (size_t)mw * (size_t)mh; px++)
        *px |= 0xFF000000u;
    ok = yamd_cover_present(x0, y0);
    (void)cx1; (void)cy1;
    return ok;
#else
    (void)ui;
    return 0;
#endif
}

/* Show the cover straight from the pixels of the frame that is about to be
 * presented, so the curtain is exactly what will replace it. */
int yamd_ui_cover_show_frame(yamd_ui *ui, const void *pixels, int width, int height, int stride) {
#if defined(_WIN32)
    HWND owner = (ui && ui->app) ? (HWND)cui_app_native_window(ui_app(ui)) : NULL;
    MONITORINFO mi;
    const uint8_t *src = (const uint8_t *)pixels;
    uint32_t *dst;
    int mw, mh, y;
    if (!owner || !pixels || width <= 0 || height <= 0 || stride < width * 4) return 0;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi)) return 0;
    mw = mi.rcMonitor.right - mi.rcMonitor.left;
    mh = mi.rcMonitor.bottom - mi.rcMonitor.top;
    if (width != mw || height != mh) return 0;
    if (!yamd_cover_prepare(mw, mh)) return 0;
    for (y = 0; y < mh; y++)
        memcpy((uint8_t *)yamd_cover.bits + (size_t)y * (size_t)mw * 4, src + (size_t)y * (size_t)stride, (size_t)mw * 4);
    for (dst = (uint32_t *)yamd_cover.bits; dst < (uint32_t *)yamd_cover.bits + (size_t)mw * (size_t)mh; dst++)
        *dst |= 0xFF000000u;
    return yamd_cover_present(mi.rcMonitor.left, mi.rcMonitor.top);
#else
    (void)ui;
    (void)pixels;
    (void)width;
    (void)height;
    (void)stride;
    return 0;
#endif
}

void yamd_ui_update_window(yamd_ui *ui) {
#if defined(_WIN32)
    HWND hwnd = (ui && ui->app) ? (HWND)cui_app_native_window(ui_app(ui)) : NULL;
    if (hwnd) UpdateWindow(hwnd);
#else
    (void)ui;
#endif
}

void yamd_ui_cover_hide(void) {
#if defined(_WIN32)
    if (yamd_cover.hwnd) ShowWindow(yamd_cover.hwnd, SW_HIDE);
#endif
}

void yamd_ui_set_ime_enabled(yamd_ui *ui, int enabled) {
    if (!ui) return;
    enabled = enabled ? 1 : 0;
#if defined(_WIN32)
    if (ui->app) {
        HWND hwnd = (HWND)cui_app_native_window(ui_app(ui));
        if (!hwnd) return;
        if (!enabled && !ui->ime_detached) {
            HIMC cur = ImmGetContext(hwnd);
            if (cur) {
                ImmNotifyIME(cur, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
                ImmReleaseContext(hwnd, cur);
            }
            ui->saved_himc = ImmAssociateContext(hwnd, NULL);
            ui->ime_detached = 1;
        } else if (enabled && ui->ime_detached) {
            ImmAssociateContext(hwnd, ui->saved_himc);
            ui->saved_himc = NULL;
            ui->ime_detached = 0;
        }
    }
#endif
    (void)enabled;
}

int yamd_ui_fullscreen(const yamd_ui *ui) {
    if (!ui) return 0;
    if (ui->app) return cui_app_window_state(ui_app(ui)) == CUI_WINDOW_FULLSCREEN ? 1 : 0;
    return ui->fullscreen;
}

int yamd_ui_set_always_on_top(yamd_ui *ui, int on) {
    if (!ui) return 0;
    on = on ? 1 : 0;
    ui->always_on_top = on;
#if defined(_WIN32)
    if (ui->app) {
        HWND hwnd = (HWND)cui_app_native_window(ui_app(ui));
        if (hwnd)
            (void)SetWindowPos(hwnd, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
#endif
    return 1;
}

int yamd_ui_always_on_top(const yamd_ui *ui) {
    return ui ? ui->always_on_top : 0;
}

void yamd_ui_clipboard_set(yamd_ui *ui, const char *text) {
    if (!ui) return;
    /* Plain-only set: stale HTML/RTF formats must never survive a plain copy. */
    ui_set_str_field(&ui->clipboard_html, NULL);
    ui_set_str_field(&ui->clipboard_rtf, NULL);
    if (ui->app) {
        /* A window: the platform's clipboard (the app's cache on Windows). */
        cui_set_clipboard_text(ui->ctx, text ? text : "");
        return;
    }
    free(ui->clipboard);
    ui->clipboard = NULL;
    if (!text) return;
    {
        size_t n = strlen(text);
        ui->clipboard = (char *)malloc(n + 1);
        if (ui->clipboard) memcpy(ui->clipboard, text, n + 1);
    }
}

const char *yamd_ui_clipboard(const yamd_ui *ui) {
    if (!ui) return "";
    if (ui->app) return cui_get_clipboard_text(ui->ctx);
    return ui->clipboard ? ui->clipboard : "";
}

#if defined(_WIN32)
/* Another process (clipboard history tools) can hold the clipboard briefly;
 * retry like CUI's Win32 backend before giving up. Owner NULL is valid. */
static int win32_clipboard_open_retry(void) {
    int tries;
    for (tries = 0; tries < 10; tries++) {
        if (OpenClipboard(NULL)) return 1;
        Sleep(5);
    }
    return 0;
}

/* Caller must hold the clipboard open. Ownership of `h` transfers to the system
 * only when SetClipboardData succeeds. */
static void win32_clipboard_put_owned(UINT format, HGLOBAL h) {
    if (!h) return;
    if (!SetClipboardData(format, h)) GlobalFree(h);
}

static void win32_clipboard_put_bytes(UINT format, const void *bytes, size_t size) {
    HGLOBAL h;
    void *dst;
    if (!bytes || size == 0) return;
    h = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)size);
    if (!h) return;
    dst = GlobalLock(h);
    if (!dst) {
        GlobalFree(h);
        return;
    }
    memcpy(dst, bytes, size);
    (void)GlobalUnlock(h);
    win32_clipboard_put_owned(format, h);
}

/* Builds a NUL-terminated UTF-16 buffer with CRLF line breaks (the CF_UNICODETEXT
 * convention, so CUI's reader converts back to the exact LF `text`). */
static WCHAR *win32_utf8_to_utf16_crlf(const char *text, SIZE_T *out_bytes) {
    const char *utf8 = text ? text : "";
    int in_n, i, o = 0;
    WCHAR *in, *out;
    *out_bytes = 0;
    in_n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (in_n <= 0) return NULL;
    if ((size_t)in_n > (size_t)-1 / (2 * sizeof(WCHAR))) return NULL;
    in = (WCHAR *)malloc((size_t)in_n * sizeof(WCHAR));
    out = (WCHAR *)malloc((size_t)in_n * 2 * sizeof(WCHAR));
    if (!in || !out) {
        free(in);
        free(out);
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, 0, utf8, -1, in, in_n) != in_n) {
        free(in);
        free(out);
        return NULL;
    }
    for (i = 0; i < in_n - 1; i++) {
        if (in[i] == L'\r') {
            out[o++] = L'\r';
            out[o++] = L'\n';
            if (i + 1 < in_n - 1 && in[i + 1] == L'\n') i++;
        } else if (in[i] == L'\n') {
            out[o++] = L'\r';
            out[o++] = L'\n';
        } else {
            out[o++] = in[i];
        }
    }
    out[o] = L'\0';
    *out_bytes = (SIZE_T)(o + 1) * sizeof(WCHAR);
    free(in);
    return out;
}
#endif /* _WIN32 */

void yamd_ui_clipboard_set_html_rtf(yamd_ui *ui, const char *text, const char *html,
                                   const char *rtf) {
    if (!ui) return;
#if defined(_WIN32)
    if (ui->app) {
        char *cf_html = NULL;
        size_t cf_len = 0;
        WCHAR *wide_text = NULL;
        SIZE_T wide_bytes = 0;
        int prepared_html = 0;
        int opened;

        if (html) {
            prepared_html = yamd_cf_html_wrap(html, strlen(html), &cf_html, &cf_len);
        }
        wide_text = win32_utf8_to_utf16_crlf(text, &wide_bytes);

        opened = win32_clipboard_open_retry();
        if (opened) {
            if (EmptyClipboard()) {
                if (wide_text && wide_bytes > 0) {
                    win32_clipboard_put_bytes(CF_UNICODETEXT, wide_text, (size_t)wide_bytes);
                }
                if (html && prepared_html && cf_html) {
                    UINT fmt_html = RegisterClipboardFormatA("HTML Format");
                    if (fmt_html != 0) {
                        /* Include the trailing NUL in the CF_HTML allocation. */
                        win32_clipboard_put_bytes(fmt_html, cf_html, cf_len + 1);
                    }
                }
                if (rtf) {
                    UINT fmt_rtf = RegisterClipboardFormatA("Rich Text Format");
                    if (fmt_rtf != 0) {
                        win32_clipboard_put_bytes(fmt_rtf, rtf, strlen(rtf) + 1);
                    }
                }
            }
            (void)CloseClipboard();
        } else {
            /* Clipboard temporarily unavailable: still place plain text via CUI. */
            cui_set_clipboard_text(ui->ctx, text ? text : "");
        }
        free(cf_html);
        free(wide_text);
        /* Keep the adapter cache in sync as a fallback and for introspection. */
        ui_set_str_field(&ui->clipboard_html, html);
        ui_set_str_field(&ui->clipboard_rtf, rtf);
        return;
    }
#endif
    /* Headless on any OS, or non-Windows windows: yamd_ui_clipboard_set stores
     * plain text and clears the rich caches, so write rich formats last. */
    yamd_ui_clipboard_set(ui, text);
    ui_set_str_field(&ui->clipboard_html, html);
    ui_set_str_field(&ui->clipboard_rtf, rtf);
}

const char *yamd_ui_clipboard_html(yamd_ui *ui) {
    if (!ui) return NULL;
#if defined(_WIN32)
    if (ui->app) {
        UINT fmt_html;
        char *frag = NULL;
        size_t frag_len = 0;
        HANDLE h;
        SIZE_T size = 0;
        const char *src;

        /* Transient OpenClipboard failure is the only case where the cached
         * value may stand in for the system clipboard. */
        if (!win32_clipboard_open_retry()) return ui->clipboard_html;

        fmt_html = RegisterClipboardFormatA("HTML Format");
        if (fmt_html == 0 || !IsClipboardFormatAvailable(fmt_html)) {
            (void)CloseClipboard();
            ui_set_str_field(&ui->clipboard_html, NULL);
            return NULL;
        }
        h = GetClipboardData(fmt_html);
        if (!h) {
            (void)CloseClipboard();
            ui_set_str_field(&ui->clipboard_html, NULL);
            return NULL;
        }
        size = GlobalSize(h);
        src = (const char *)GlobalLock(h);
        if (src && yamd_cf_html_extract(src, (size_t)size, &frag, &frag_len)) {
            free(ui->clipboard_html);
            ui->clipboard_html = frag;
            frag = NULL;
        } else {
            ui_set_str_field(&ui->clipboard_html, NULL);
        }
        free(frag);
        if (src) (void)GlobalUnlock(h);
        (void)CloseClipboard();
        return ui->clipboard_html;
    }
#endif
    return ui->clipboard_html;
}

const char *yamd_ui_clipboard_rtf(yamd_ui *ui) {
    if (!ui) return NULL;
#if defined(_WIN32)
    if (ui->app) {
        UINT fmt_rtf;
        HANDLE h;
        SIZE_T size = 0;
        const char *src = NULL;
        char *copy = NULL;
        size_t n = 0;

        if (!win32_clipboard_open_retry()) return ui->clipboard_rtf;
        fmt_rtf = RegisterClipboardFormatA("Rich Text Format");
        if (fmt_rtf == 0 || !IsClipboardFormatAvailable(fmt_rtf)) {
            (void)CloseClipboard();
            ui_set_str_field(&ui->clipboard_rtf, NULL);
            return NULL;
        }
        h = GetClipboardData(fmt_rtf);
        if (!h) {
            (void)CloseClipboard();
            ui_set_str_field(&ui->clipboard_rtf, NULL);
            return NULL;
        }
        size = GlobalSize(h);
        src = (const char *)GlobalLock(h);
        if (src) {
            while ((SIZE_T)n < size && src[n] != '\0') n++;
            copy = (char *)malloc(n + 1);
            if (copy) {
                if (n > 0) memcpy(copy, src, n);
                copy[n] = '\0';
            }
            (void)GlobalUnlock(h);
        }
        (void)CloseClipboard();
        if (copy) {
            free(ui->clipboard_rtf);
            ui->clipboard_rtf = copy;
        }
        return ui->clipboard_rtf;
    }
#endif
    return ui->clipboard_rtf;
}

int yamd_ui_open_url(yamd_ui *ui, const char *url) {
    if (!ui || !url || !url[0]) return 0;
    snprintf(ui->opened_url, sizeof ui->opened_url, "%s", url);
    if (ui->app) return cui_app_open_url(url) ? 1 : 0;
    return 1;
}

const char *yamd_ui_opened_url(const yamd_ui *ui) {
    return ui ? ui->opened_url : "";
}

void yamd_ui_set_text_input_rect(yamd_ui *ui, float x, float y, float w, float h) {
    if (!ui || !ui->ctx) return;
    cui_set_text_input_rect(ui->ctx, (cui_rect){x, y, w, h});
}

int yamd_ui_window_geometry(const yamd_ui *ui, yamd_window_geometry *out) {
    cui_window_placement pl;
    if (!ui || !out || !ui->app) return 0;
    memset(out, 0, sizeof *out);
    if (!cui_app_placement(NULL, &pl)) return 0;
    out->valid = 1;
    out->x = pl.x;
    out->y = pl.y;
    out->width = pl.width;
    out->height = pl.height;
    out->maximized = pl.state == CUI_WINDOW_MAXIMIZED ? 1 : 0;
    out->has_position = pl.has_position ? 1 : 0;
    return 1;
}

void yamd_ui_set_dark(yamd_ui *ui, int dark) {
    if (!ui || !ui->ctx) return;
    cui_set_theme(ui->ctx, dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
}

/* ---- frames ---- */

void yamd_ui_begin(yamd_ui *ui, float dt) {
    ui->run_count = 0;
    ui->rect_count = 0;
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
    case YAMD_UI_KEY_DELETE: return CUI_KEY_DELETE;
    case YAMD_UI_KEY_ENTER: return CUI_KEY_ENTER;
    case YAMD_UI_KEY_TAB: return CUI_KEY_TAB;
    case YAMD_UI_KEY_LEFT: return CUI_KEY_LEFT;
    case YAMD_UI_KEY_RIGHT: return CUI_KEY_RIGHT;
    case YAMD_UI_KEY_UP: return CUI_KEY_UP;
    case YAMD_UI_KEY_DOWN: return CUI_KEY_DOWN;
    case YAMD_UI_KEY_HOME: return CUI_KEY_HOME;
    case YAMD_UI_KEY_END: return CUI_KEY_END;
    case YAMD_UI_KEY_PAGE_UP: return CUI_KEY_PAGE_UP;
    case YAMD_UI_KEY_PAGE_DOWN: return CUI_KEY_PAGE_DOWN;
    case YAMD_UI_KEY_ESCAPE: return CUI_KEY_ESCAPE;
    case YAMD_UI_KEY_S: return CUI_KEY_S;
    case YAMD_UI_KEY_A: return CUI_KEY_A;
    default: return CUI_KEY_NONE;
    }
}

/* The other direction: what the window named, in this adapter's terms. Every
 * other key is YAMD_UI_KEY_OTHER; the event keeps the window's own value in
 * `raw`, which is what a declined key is put back with. */
static yamd_ui_key from_cui_key(cui_key key) {
    switch (key) {
    case CUI_KEY_BACKSPACE: return YAMD_UI_KEY_BACKSPACE;
    case CUI_KEY_DELETE: return YAMD_UI_KEY_DELETE;
    case CUI_KEY_ENTER: return YAMD_UI_KEY_ENTER;
    case CUI_KEY_TAB: return YAMD_UI_KEY_TAB;
    case CUI_KEY_LEFT: return YAMD_UI_KEY_LEFT;
    case CUI_KEY_RIGHT: return YAMD_UI_KEY_RIGHT;
    case CUI_KEY_UP: return YAMD_UI_KEY_UP;
    case CUI_KEY_DOWN: return YAMD_UI_KEY_DOWN;
    case CUI_KEY_HOME: return YAMD_UI_KEY_HOME;
    case CUI_KEY_END: return YAMD_UI_KEY_END;
    case CUI_KEY_PAGE_UP: return YAMD_UI_KEY_PAGE_UP;
    case CUI_KEY_PAGE_DOWN: return YAMD_UI_KEY_PAGE_DOWN;
    case CUI_KEY_ESCAPE: return YAMD_UI_KEY_ESCAPE;
    case CUI_KEY_S: return YAMD_UI_KEY_S;
    case CUI_KEY_A: return YAMD_UI_KEY_A;
    default: return YAMD_UI_KEY_OTHER;
    }
}

/* ---- window input capture ---- */

/* A key or a text event, on its way to CUI. Returns true when the canvas has
 * taken it: it is now one queued event, and CUI will not act on it. */
static bool capture_window_input(cui_ctx *ctx, const cui_input_event *ev, void *user) {
    yamd_ui *ui = (yamd_ui *)user;
    yamd_ui_queued *q;
    if (!ui || ui->injecting) return false;
    if (ui->modal_key_hook && ev->kind == CUI_INPUT_KEY && ev->key != CUI_KEY_NONE) {
        if (ui->modal_key_hook(ui->modal_key_hook_user, (int)ev->key, ev->down, (int)ev->mods))
            return true;
    }
    if (!ui->key_canvas) return false;
    /* A release is CUI's. It is what clears the physical key state - state this
     * capture keeps from seeing - and the queue has one event per press, not a
     * pair, so a release that arrived twice would edit twice. */
    if (ev->kind == CUI_INPUT_KEY && !ev->down) return false;
    /* A modifier on its own (the backends report it as CUI_KEY_NONE) is CUI's
     * too: it is what keeps cui_shortcut's modifier state current, and it is
     * not a key the canvas could edit with. */
    if (ev->kind == CUI_INPUT_KEY && ev->key == CUI_KEY_NONE) return false;
    /* The canvas takes keys only while CUI says it owns component input: it is
     * focused, it asked for component input, and no popup covers it. A menu
     * that opened over the canvas keeps its own keys. */
    if (!cui_component_has_input(ctx, (cui_id)ui->key_canvas)) return false;
    switch (ev->kind) {
    case CUI_INPUT_KEY: {
        yamd_ui_event key;
        memset(&key, 0, sizeof key);
        key.kind = YAMD_UI_EVENT_KEY;
        key.key = from_cui_key(ev->key);
        key.raw = (int)ev->key;
        set_mods(&key, (ev->mods & CUI_MOD_CTRL) != 0, (ev->mods & CUI_MOD_SHIFT) != 0,
                 (ev->mods & CUI_MOD_ALT) != 0);
        key.super = (ev->mods & CUI_MOD_SUPER) != 0;
        /* A window accelerator is CUI's: `cui_shortcut` reads the key state this
         * capture would otherwise keep CUI from ever setting. */
        if (ui->key_filter && !ui->key_filter(ui->key_filter_user, &key)) return false;
        q = next_slot(ui);
        /* A full queue refuses the event rather than losing it: CUI handling it
         * once is better than a key that reaches neither the canvas nor CUI. */
        if (!q) return false;
        q->ev = key;
        q->text = NULL;
        return true;
    }
    case CUI_INPUT_TEXT:
        if (!ev->text || !ev->text[0]) return false;
        yamd_ui_push_text(ui, ev->text);
        return true;
    default:
        return false;
    }
}

void yamd_ui_set_key_filter(yamd_ui *ui, yamd_ui_key_filter_fn fn, void *user) {
    if (!ui) return;
    ui->key_filter = fn;
    ui->key_filter_user = fn ? user : NULL;
}

void yamd_ui_set_modal_key_hook(yamd_ui *ui, yamd_ui_modal_key_fn fn, void *user) {
    if (!ui) return;
    ui->modal_key_hook = fn;
    ui->modal_key_hook_user = fn ? user : NULL;
    /* Ensure the capture hook is installed even if a caller never focused a
     * document canvas; the existing canvas capture is shared, not replaced. */
    if (fn) cui_set_input_hook(ui->ctx, capture_window_input, ui);
    else if (ui->key_canvas) cui_set_input_hook(ui->ctx, capture_window_input, ui);
}

void yamd_ui_capture_keys(yamd_ui *ui, uint32_t canvas_id) {
    bool keep = (canvas_id != 0 || (ui && ui->modal_key_hook)) ? true : false;
    if (!ui || ui->key_canvas == canvas_id) return;
    ui->key_canvas = canvas_id;
    cui_set_input_hook(ui->ctx, keep ? capture_window_input : NULL, keep ? ui : NULL);
}

uint32_t yamd_ui_wheel_id(yamd_ui *ui) {
    if (!ui) return 0;
    if (!ui->wheel_id) ui->wheel_id = (uint32_t)cui_make_id(ui->ctx, "editor-wheel");
    return ui->wheel_id;
}

void yamd_ui_take_wheel(yamd_ui *ui) {
    cui_vec2 delta;
    cui_vec2 at;
    if (!ui) return;
    if (!cui_wheel_take(ui->ctx, (cui_id)yamd_ui_wheel_id(ui), &delta)) return;
    at = cui_mouse_pos(ui->ctx);
    yamd_ui_push_scroll(ui, at.x, at.y, delta.x, delta.y);
}

/* Forwards an unhandled event to CUI, so menus, scroll areas and text fields
 * the shell builds keep working beside the editor.
 *
 * `injecting` is what keeps a captured key from coming straight back into the
 * queue: the hook runs inside these calls, and it has to let them through. */
static void forward_to_cui(yamd_ui *ui, const yamd_ui_event *ev) {
    int mods = 0;
    if (ev->ctrl) mods |= CUI_MOD_CTRL;
    if (ev->shift) mods |= CUI_MOD_SHIFT;
    if (ev->alt) mods |= CUI_MOD_ALT;
    switch (ev->kind) {
    case YAMD_UI_EVENT_KEY: {
        /* The window's own key when there is one: a key this header has no
         * name for is still CUI's to interpret (its menus and text fields use
         * cui_shortcut and cui_key_pressed, which need the real value). */
        cui_key k = ev->raw ? (cui_key)ev->raw : to_cui_key((yamd_ui_key)ev->key);
        if (k != CUI_KEY_NONE) {
            ui->injecting = 1;
            cui_input_key(ui->ctx, k, true, mods);
            cui_input_key(ui->ctx, k, false, mods);
            ui->injecting = 0;
        }
        break;
    }
    case YAMD_UI_EVENT_TEXT:
        if (ev->text) {
            ui->injecting = 1;
            cui_input_text(ui->ctx, ev->text);
            ui->injecting = 0;
        }
        break;
    case YAMD_UI_EVENT_SCROLL:
        /* Nothing. A wheel enters this queue only through the canvas's own
         * wheel region (yamd_ui_take_wheel), which means CUI has already
         * decided the canvas owns it; putting it back would land on the same
         * region next frame and come round again, one notch for ever. A wheel
         * that was not the canvas's never entered the queue at all. */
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

void yamd_ui_record_rect(yamd_ui *ui, float x, float y, float w, float h) {
    yamd_ui_rect_run *r;
    if (!ui || ui->rect_count >= YAMD_UI_MAX_RUNS) return;
    r = &ui->rects[ui->rect_count++];
    r->x = x;
    r->y = y;
    r->w = w;
    r->h = h;
}

const yamd_ui_rect_run *yamd_ui_rect_runs(const yamd_ui *ui, int *count) {
    if (count) *count = ui ? ui->rect_count : 0;
    return ui ? ui->rects : NULL;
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

void yamd_ui_image_update_rows(yamd_ui *ui, yamd_ui_image image, int y, int rows,
                               int full_width, int full_height, const void *rgba) {
    if (!ui || !image || !rgba || full_width <= 0 || full_height <= 0) return;
    if (y < 0 || rows <= 0 || y > full_height - rows) return;
    cui_image_update(ui->ctx, (cui_texture)image, 0, y, full_width, rows,
                     (const unsigned char *)rgba + (size_t)y * (size_t)full_width * 4u,
                     full_width * 4);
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

void yamd_ui_image_draw(yamd_ui *ui, yamd_ui_image image, float width, float height) {
    cui_image_opts opts;
    if (!ui || !image || !(width > 0.0f) || !(height > 0.0f)) return;
    memset(&opts, 0, sizeof opts);
    opts.width = CUI_PX(width);
    opts.height = CUI_PX(height);
    cui_image_ex(ui->ctx, (cui_texture)image, &opts);
}

void yamd_ui_image_destroy(yamd_ui *ui, yamd_ui_image image) {
    if (!ui || !image) return;
    cui_image_destroy(ui->ctx, (cui_texture)image);
}

float yamd_ui_scale(yamd_ui *ui) {
    if (!ui) return 1.0f;
    /* The context's scale is authoritative: a window moved to another monitor
     * changes DPI without rebuilding this adapter. */
    if (ui->ctx) {
        float s = cui_dpi_scale(ui->ctx);
        if (s > 0.0f) return s;
    }
    return ui->scale > 0.0f ? ui->scale : 1.0f;
}

void yamd_ui_board_compute_fit(float vw, float vh, const float content[4],
                               float min_zoom, float max_zoom, float out_view[3]) {
    float bw, bh, z, zmin, zmax;
    if (!out_view) return;
    out_view[0] = 0.0f;
    out_view[1] = 0.0f;
    out_view[2] = 1.0f;
    if (!content || !(vw > 0.0f) || !(vh > 0.0f)) return;
    zmin = min_zoom > 0.0f ? min_zoom : 0.06f;
    zmax = max_zoom >= zmin ? max_zoom : 4.0f;
    if (zmax > 1.0f) zmax = 1.0f;   /* frame at natural size at most, like CUI's F */
    bw = content[2] > 1.0f ? content[2] : 1.0f;
    bh = content[3] > 1.0f ? content[3] : 1.0f;
    {
        float uw = vw - 88.0f > 60.0f ? vw - 88.0f : 60.0f;
        float uh = vh - 88.0f > 60.0f ? vh - 88.0f : 60.0f;
        float zx = uw / bw, zy = uh / bh;
        z = zx < zy ? zx : zy;
    }
    if (z < zmin) z = zmin;
    if (z > zmax) z = zmax;
    out_view[2] = z;
    out_view[0] = vw * 0.5f - (content[0] + bw * 0.5f) * z;
    out_view[1] = vh * 0.5f - (content[1] + bh * 0.5f) * z;
}

static void board_draw_item_content(cui_ctx *ctx, const yamd_ui_board_item *it, float rw) {
    cui_text_opts to;
    float fsize = it->font_size > 0.0f ? it->font_size : 13.0f;
    const char *s = it->text ? it->text : "";
    const char *p;
    int lines = 1;
    float est_h, inner_h, sh, pad = 8.0f;
    cui_box sp;

    for (p = s; *p; p++) if (*p == '\n') lines++;
    est_h = (float)lines * fsize * 1.3f;
    inner_h = (it->h > 2.0f * pad) ? it->h - 2.0f * pad : 0.0f;
    if (inner_h > est_h + 4.0f) {
        sh = (inner_h - est_h) * 0.5f - 3.0f;
        if (sh > 1.0f) {
            memset(&sp, 0, sizeof sp);
            sp.id = "sp";
            sp.height = CUI_PX(sh);
            sp.width = CUI_PX(1.0f);
            cui_box_begin(ctx, &sp);
            cui_box_end(ctx);
        }
    }
    memset(&to, 0, sizeof to);
    to.size = fsize;
    to.align = CUI_TEXT_CENTER;
    to.width = CUI_PX(rw - 2.0f * pad > 16.0f ? rw - 2.0f * pad : 16.0f);
    to.line_height = 1.3f;
    cui_text_ex(ctx, s, &to);
}

void yamd_ui_board_draw(yamd_ui *ui, const char *id_str,
                        yamd_ui_board_item *items, int item_count,
                        const yamd_ui_board_link *links, int link_count,
                        yamd_ui_board_opts *opts) {
    static const float k_steps[] = { 0.1f, 0.2f, 0.33f, 0.5f, 0.67f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };
    cui_ctx *ctx;
    cui_vec2 vp;
    cui_board_opts bo;
    cui_node_view view;
    float min_z, max_z;
    int i, del_id;

    if (!ui || !(ctx = ui->ctx) || !opts) return;

    vp = cui_viewport_size(ctx);
    if (opts->width <= 0.0f) {
        float w = vp.x - 112.0f;
        if (w > 1200.0f) w = 1200.0f;
        if (w < 300.0f) w = 300.0f;
        opts->width = w;
    }
    if (opts->height <= 0.0f) {
        float h = vp.y - 210.0f;
        if (h > 740.0f) h = 740.0f;
        if (h < 220.0f) h = 220.0f;
        opts->height = h;
    }
    min_z = opts->min_zoom > 0.0f ? opts->min_zoom : 0.06f;
    max_z = opts->max_zoom > min_z ? opts->max_zoom : 4.0f;

    view.x = opts->view[0];
    view.y = opts->view[1];
    view.zoom = opts->view[2] > 0.0f ? opts->view[2] : 1.0f;

    if (opts->fit_requested) {
        yamd_ui_board_compute_fit(opts->width, opts->height, opts->content, min_z, max_z, opts->view);
        view.x = opts->view[0];
        view.y = opts->view[1];
        view.zoom = opts->view[2];
        opts->fit_requested = 0;
    }

    memset(&bo, 0, sizeof bo);
    bo.width = CUI_PX(opts->width);
    bo.height = CUI_PX(opts->height);
    bo.min_zoom = min_z;
    bo.max_zoom = max_z;
    bo.minimap = opts->minimap != 0;
    bo.no_grid = false;
    bo.read_only = opts->allow_move == 0;
    bo.no_connect = true;       /* a viewer never draws new lines by hand */
    bo.drag_selects = false;    /* dragging empty canvas pans instead */

    if (!cui_board_begin_ex(ctx, id_str ? id_str : "diagram-board", &view, &bo)) return;

    /* Consume (and ignore) destructive edit events: the model is read-only
     * apart from card positions. */
    while (cui_board_item_deleted(ctx, &del_id)) { }
    while (cui_board_link_removed(ctx, &del_id)) { }

    for (i = 0; i < item_count; i++) {
        const yamd_ui_board_item *it = &items[i];
        cui_board_item_opts io;
        cui_rect r = { it->x, it->y, it->w > 4.0f ? it->w : 4.0f, it->h > 4.0f ? it->h : 4.0f };

        memset(&io, 0, sizeof io);
        io.fixed_size = true;
        io.locked = !(opts->allow_move != 0 && it->movable);
        io.pad = 8.0f;
        if (it->is_group_pin || it->shape == 1) io.radius = -1.0f; /* pill */
        else if (it->shape == 2 || it->shape == 6) io.radius = 12.0f;
        else io.radius = 7.0f;
        if (it->is_group_pin) io.tone = CUI_TONE_ACCENT;
        else if (it->shape == 6) io.tone = CUI_TONE_INFO;
        else if (it->shape == 2) io.tone = CUI_TONE_WARNING;
        else io.tone = CUI_TONE_NEUTRAL;

        if (cui_board_item_begin_ex(ctx, it->id, &r, &io)) {
            board_draw_item_content(ctx, it, r.w);
            cui_board_item_end(ctx);
        }
        if (it->movable && opts->allow_move != 0) {
            items[i].x = r.x;
            items[i].y = r.y;
        }
    }

    for (i = 0; i < link_count; i++) {
        const yamd_ui_board_link *lk = &links[i];
        cui_board_link_opts lo;
        if (lk->from < 0 || lk->from >= item_count || lk->to < 0 || lk->to >= item_count)
            continue;
        memset(&lo, 0, sizeof lo);
        lo.path = CUI_BOARD_CURVE;
        lo.dash = lk->dashed ? CUI_BOARD_DASHED : CUI_BOARD_SOLID;
        lo.start_cap = lk->start_arrow ? CUI_BOARD_CAP_ARROW : CUI_BOARD_CAP_NONE;
        lo.end_cap = lk->end_arrow ? CUI_BOARD_CAP_ARROW : CUI_BOARD_CAP_NONE;
        lo.label = (lk->label && lk->label[0]) ? lk->label : NULL;
        lo.width = 1.5f;
        (void)cui_board_link_ex(ctx, lk->id, items[lk->from].id, items[lk->to].id, &lo);
    }
    cui_board_end(ctx);

    /* Native CUI zoom in/out/fit rail, anchored on the board's left edge away
     * from the bottom-right minimap. */
    {
        cui_canvas_controls_opts co;
        char ctrl_id[128];
        const char *base = id_str ? id_str : "diagram-board";
        snprintf(ctrl_id, sizeof ctrl_id, "%s-controls", base);
        memset(&co, 0, sizeof co);
        co.steps = k_steps;
        co.step_count = (int)(sizeof k_steps / sizeof k_steps[0]);
        co.content.x = opts->content[0];
        co.content.y = opts->content[1];
        co.content.w = opts->content[2];
        co.content.h = opts->content[3];
        co.start_side = true;
        (void)cui_canvas_controls_ex(ctx, ctrl_id, &view, &co);
    }

    opts->view[0] = view.x;
    opts->view[1] = view.y;
    opts->view[2] = view.zoom;
}

