/* The adapter: the only module that calls CUI (docs/04 §4.1 rule 2).
 *
 * Everything above it — the shell, the editor canvas, the app — speaks in the
 * terms declared here, so a CUI upgrade is checked in one file.
 */
#ifndef YAMD_SHELL_UI_CUI_H
#define YAMD_SHELL_UI_CUI_H

#include <stddef.h>
#include <stdint.h>

#include <cui/cui.h>
#include <cui/cui_app.h>

typedef enum yamd_ui_key {
    YAMD_UI_KEY_NONE = 0,
    YAMD_UI_KEY_BACKSPACE,
    YAMD_UI_KEY_DELETE,
    YAMD_UI_KEY_ENTER,
    YAMD_UI_KEY_TAB,
    YAMD_UI_KEY_LEFT,
    YAMD_UI_KEY_RIGHT,
    YAMD_UI_KEY_UP,
    YAMD_UI_KEY_DOWN,
    YAMD_UI_KEY_HOME,
    YAMD_UI_KEY_END,
    YAMD_UI_KEY_PAGE_UP,
    YAMD_UI_KEY_PAGE_DOWN,
    YAMD_UI_KEY_ESCAPE,
    YAMD_UI_KEY_S,
    YAMD_UI_KEY_A,
    YAMD_UI_KEY_OTHER
} yamd_ui_key;

/* One input event, in YaMD's own terms. The adapter turns CUI events into
 * these, so the editor never names a CUI type (docs/04 §4.3 step 1). */
typedef struct yamd_ui_event {
    int kind;            /* YAMD_UI_EVENT_* */
    int key;             /* yamd_ui_key for key events */
    /* The key as the window named it, for a key this header has no name for.
     * The adapter puts it back when the route declines the event, so a shortcut
     * CUI handles itself is not lost by being routed through the canvas first.
     * Opaque above the adapter; 0 when the event did not come from a window. */
    int raw;
    int ctrl, shift, alt;
    /* Command on the Mac. Separate from `ctrl` because a window accelerator is
     * CUI_MOD_PRIMARY (Ctrl here, Command there) and the capture has to leave
     * that key alone on both platforms. */
    int super;
    int repeat;
    const char *text;    /* borrowed; valid during the callback */
    size_t text_len;
    /* Where a pointer event happened, in points. */
    float x, y;
    /* A wheel event's motion, in *lines* - CUI's unit, kept so that "one notch"
     * means the same thing to the canvas and to the widgets beside it. `dy`
     * follows CUI's sign: positive scrolls up, which is the opposite of the
     * document's scroll offset. Zero for every other kind of event. */
    float dx, dy;
} yamd_ui_event;

enum {
    YAMD_UI_EVENT_KEY = 1,
    YAMD_UI_EVENT_TEXT,
    YAMD_UI_EVENT_MOUSE_DOWN,
    YAMD_UI_EVENT_MOUSE_UP,
    YAMD_UI_EVENT_MOUSE_MOVE,
    YAMD_UI_EVENT_SCROLL,
    YAMD_UI_EVENT_FOCUS,
    YAMD_UI_EVENT_FILE_DROP
};

typedef int (*yamd_ui_route_fn)(void *user, const yamd_ui_event *ev);

/* One text run the frame asked CUI to draw, recorded so that the interaction
 * tests can assert on what was drawn without reading pixels
 * (docs/06 §6.3.2 "结果读取"). */
typedef struct yamd_ui_text_run {
    const char *text;    /* arena-owned, valid until the next frame */
    float x, y;
    float size;
    int is_bold;
} yamd_ui_text_run;

/* A filled bar a frame drew, recorded the way text runs are (the caret, and
 * the selection's highlight once there is one). Canvas-local points. */
typedef struct yamd_ui_rect_run {
    float x, y, w, h;
} yamd_ui_rect_run;

typedef struct yamd_ui yamd_ui;

/* The window's saved place and size, in the adapter's neutral terms. `valid`
 * means a window backend reported or a session supplied it; `has_position`
 * false means the system chooses where the window opens. */
typedef struct yamd_window_geometry {
    int valid;
    int x, y;
    int width, height;
    int maximized;
    int has_position;
} yamd_window_geometry;

/* Creates a context that draws with the software renderer into a buffer of
 * `width` x `height` points at `scale`. Headless: no window is involved, which
 * is what the interaction tests use (docs/06 §6.3.2). */
yamd_ui *yamd_ui_create(int width, int height, float scale);
/* Creates the context for a real window, or NULL when there is none. */
yamd_ui *yamd_ui_create_in_app(cui_app *app);
/* Wraps a context the window owns, for a frame callback that is handed one. */
yamd_ui *yamd_ui_create_for_ctx(cui_ctx *ctx);
void yamd_ui_destroy(yamd_ui *ui);
/* Non-zero iff `ui` is still a live adapter context registered by a
 * yamd_ui_create* call. Compares pointers without dereferencing `ui`, so it is
 * safe on a cached pointer whose owner window has already been destroyed. */
int yamd_ui_is_registered(yamd_ui *ui);

cui_ctx *yamd_ui_ctx(yamd_ui *ui);

/* The clipboard. A window's context forwards to the platform's hooks
 * (cui_set_clipboard_text / cui_get_clipboard_text); a headless context has no
 * platform, so the adapter keeps the text itself - which is what the
 * interaction tests read and write. Getting returns "" when nothing was set,
 * and the returned pointer is the adapter's until the next set. */
void yamd_ui_clipboard_set(yamd_ui *ui, const char *text);
const char *yamd_ui_clipboard(const yamd_ui *ui);

/* Multi-format clipboard (FR-CLIP-001, FR-CLIP-002, FR-CLIP-003).
 * `html` is an HTML *fragment* (not a full CF_HTML byte stream: on Windows with a
 * window, the adapter wraps it via yamd_cf_html_wrap). `text`, `html` and `rtf`
 * are placed into the clipboard together in one transaction (CF_UNICODETEXT,
 * registered "HTML Format", registered "Rich Text Format"). Pass NULL for
 * `html` or `rtf` to omit that format; `text == NULL` writes empty plain text.
 * On headless contexts and non-Windows platforms all three are kept in the
 * adapter's clipboard cache. A later plain yamd_ui_clipboard_set replaces the
 * clipboard with plain text only and clears HTML/RTF formats and caches.
 *
 * yamd_ui_clipboard_html returns the NUL-terminated HTML fragment or NULL when
 * none is available. The returned pointer is owned by `ui` and stays valid until
 * the next clipboard set on `ui` or yamd_ui_destroy. yamd_ui_clipboard_rtf follows
 * the same rule for RTF. Both return NULL for `ui == NULL`. */
void yamd_ui_clipboard_set_html_rtf(yamd_ui *ui, const char *text, const char *html,
                                   const char *rtf);
const char *yamd_ui_clipboard_html(yamd_ui *ui);
const char *yamd_ui_clipboard_rtf(yamd_ui *ui);
/* Opens a URL with the desktop's default handler (the system browser). A
 * headless context launches nothing and only records the request for
 * `yamd_ui_opened_url`, so tests can verify links without a browser window.
 * Returns 1 when the request was taken. */
int yamd_ui_open_url(yamd_ui *ui, const char *url);
const char *yamd_ui_opened_url(const yamd_ui *ui);
/* Tells the system where the input method should put its candidate window, in
 * window points. Called while the document canvas owns keyboard input; a
 * headless context without a platform hook ignores it. */
void yamd_ui_set_text_input_rect(yamd_ui *ui, float x, float y, float w, float h);
/* The adapter that owns this CUI context, for paint callbacks that receive
 * only the context. */
yamd_ui *yamd_ui_from_ctx(cui_ctx *ctx);

/* Reads the running window's normal placement from the backend. Returns 0 for
 * a headless context or when the backend has no window. */
int yamd_ui_window_geometry(const yamd_ui *ui, yamd_window_geometry *out);

/* A frame: begin, the caller's build callback, end. The inside of one frame. */
void yamd_ui_begin(yamd_ui *ui, float dt);
void yamd_ui_end(yamd_ui *ui);
/* Records a text run drawn this frame; called from the adapter's paint helpers. */
void yamd_ui_record_text(yamd_ui *ui, const char *text, size_t len, float x, float y, float size);

/* Input, queued until the next frame dispatches it (docs/04 §4.3). */
void yamd_ui_push_event(yamd_ui *ui, const yamd_ui_event *ev);
void yamd_ui_push_key(yamd_ui *ui, yamd_ui_key key, int ctrl, int shift, int alt);
void yamd_ui_push_text(yamd_ui *ui, const char *utf8);
void yamd_ui_push_mouse(yamd_ui *ui, int kind, float x, float y);
/* The wheel at (x, y), `dx` across and `dy` down, in lines. Positive `dy`
 * scrolls the content up, as CUI's own entry point does. */
void yamd_ui_push_scroll(yamd_ui *ui, float x, float y, float dx, float dy);
/* Dispatches the queued events through `route`; called between begin and end. */
void yamd_ui_dispatch(yamd_ui *ui, yamd_ui_route_fn route, void *user);
int yamd_ui_pending_events(const yamd_ui *ui);

/* ---- the window's own input ------------------------------------------------
 * A window delivers input through CUI's entry points (cui_input_key and its
 * siblings), which handle an event before any component sees it. The two calls
 * below put the canvas in front instead, so the same queue a headless test
 * pushes into is the one a person's keys and wheel arrive in (docs/04 §4.3).
 *
 * Keys and text: captured, queued, and given back to CUI when the route
 * declines them - a key that is not the canvas's business still reaches the
 * menu bar and the widgets beside it, in the same frame.
 *
 * The pointer is deliberately not captured. Hover, press, click and
 * double-click all come from state only CUI keeps, so taking a mouse event here
 * would leave every widget beside the canvas blind. The wheel goes through
 * CUI's wheel region instead: it hit-tests against the layout, so a wheel over
 * a canvas that a popup covers belongs to the popup, which a rectangle kept in
 * this adapter could not know. */

/* Queues keys and text while CUI says this component owns component input: the
 * submitted canvas with `component_input` set, focused, and not covered by a
 * popup. Pass 0 to stop. Call it with the canvas id after submitting it. */
void yamd_ui_capture_keys(yamd_ui *ui, uint32_t canvas_id);

/* Asked before a key is captured: return 1 for "the canvas's" (queue it), 0 for
 * "CUI's" (leave it alone). A key left to CUI is one `cui_key_pressed` reports,
 * which is the only way a window-wide accelerator can see it - the capture runs
 * in front of CUI's own input handling, so a key taken here is never a
 * shortcut. NULL (the default) takes every key the canvas may take. */
typedef int (*yamd_ui_key_filter_fn)(void *user, const yamd_ui_event *ev);
void yamd_ui_set_key_filter(yamd_ui *ui, yamd_ui_key_filter_fn fn, void *user);

/* Modal dialog key hook (enlarged-viewer annotations): runs inside the window
 * input capture for both key presses and releases before component-input
 * checks. Return true to consume the event (CUI never sees key state or text
 * shortcuts); return false to leave it to CUI. Never build UI inside it. */
typedef bool (*yamd_ui_modal_key_fn)(void *user, int key, bool down, int mods);
void yamd_ui_set_modal_key_hook(yamd_ui *ui, yamd_ui_modal_key_fn fn, void *user);

/* Detaches (enabled == 0) or re-attaches (enabled != 0) the native IME input
 * context on the window. Non-ASCII hotkey tools in a modal viewer detach IME
 * so Chinese IMEs do not swallow single-letter shortcuts into a composition
 * buffer; text editing inside the modal re-enables it. Idempotent and a
 * no-op off Windows. */
void yamd_ui_set_ime_enabled(yamd_ui *ui, int enabled);

/* The id to mark the canvas's rectangle with from its paint callback
 * (`cui_wheel_region`), and the id `yamd_ui_take_wheel` takes with. Stable for
 * the lifetime of the context. */
uint32_t yamd_ui_wheel_id(yamd_ui *ui);

/* Moves this frame's wheel over the canvas into the queue, when one landed
 * there; a wheel elsewhere stays with CUI and never enters the queue. Called
 * between begin and dispatch, after the frame has laid the canvas out. */
void yamd_ui_take_wheel(yamd_ui *ui);

/* The text runs of the last completed frame. */
const yamd_ui_text_run *yamd_ui_text_runs(const yamd_ui *ui, int *count);
/* Records a bar the frame drew; the rects of the last frame. */
void yamd_ui_record_rect(yamd_ui *ui, float x, float y, float w, float h);
const yamd_ui_rect_run *yamd_ui_rect_runs(const yamd_ui *ui, int *count);
/* True when some text run of the last frame contains `needle`. */
int yamd_ui_drew_text(const yamd_ui *ui, const char *needle);

/* Renders the last completed frame into `rgba` (width*height*4 bytes). */
void yamd_ui_render(yamd_ui *ui, unsigned char *rgba, int width, int height);
/* Writes the last frame to a PNG, for a person to look at. */
int yamd_ui_write_png(yamd_ui *ui, const char *path);

/* The document font: a system font with CJK coverage when one is found, so
 * that Chinese text is drawn, not boxes (docs/04 §4.10.1, V4). Returns -1
 * when only the built-in Latin font is available. */
cui_font yamd_ui_document_font(yamd_ui *ui);
/* The path of the font that covers CJK, or NULL. Recorded for the M0 report. */
const char *yamd_ui_cjk_font_path(yamd_ui *ui);
/* The path of the Korean fallback font loaded after CJK, or NULL. */
const char *yamd_ui_korean_font_path(yamd_ui *ui);

/* Theme: light or dark. */
void yamd_ui_set_dark(yamd_ui *ui, int dark);

/* ---- pictures -----------------------------------------------------------------
 * A document view paints into its own pixel buffer and hands the result over as
 * one picture: a frame is a single draw call, and the pixels never travel
 * through the widget layer. 0 means "no picture".
 *
 * The picture belongs to the context it was made in, so a view must release it
 * before its `yamd_ui` is destroyed - the same rule as any other CUI handle. */
typedef uintptr_t yamd_ui_image;
#define YAMD_UI_IMAGE_NONE ((yamd_ui_image)0)

/* `rgba` is width * height * 4 bytes, straight alpha (not premultiplied). */
yamd_ui_image yamd_ui_image_create(yamd_ui *ui, int width, int height, const void *rgba);
/* Replaces the whole picture; the size must be the one it was created with. */
void yamd_ui_image_update(yamd_ui *ui, yamd_ui_image image, int width, int height,
                          const void *rgba);
/* Replaces rows [y, y + rows) of a picture created at full_width x full_height;
 * `rgba` points at the whole picture's buffer (not at row y). */
void yamd_ui_image_update_rows(yamd_ui *ui, yamd_ui_image image, int y, int rows,
                               int full_width, int full_height, const void *rgba);
/* Draws the whole picture into a rectangle of points, stretched to fit. */
void yamd_ui_image_paint(yamd_ui *ui, yamd_ui_image image, float x, float y, float width,
                         float height);
/* Draws the picture as a layout component of width x height points: unlike a
 * paint callback it takes part in the surrounding row or column. */
void yamd_ui_image_draw(yamd_ui *ui, yamd_ui_image image, float width, float height);
void yamd_ui_image_destroy(yamd_ui *ui, yamd_ui_image image);

/* The device scale the context draws at: points to pixels. A view that paints
 * its own pixels uses it to stay sharp on a high-density screen. */
float yamd_ui_scale(yamd_ui *ui);

/* Borderless monitor-filling window and always-on-top state (FR-WYS-006).
 * Win32 applies to the native HWND; headless and other backends keep the flag. */
int yamd_ui_set_fullscreen(yamd_ui *ui, int on);
int yamd_ui_set_present_software(yamd_ui *ui, int on);
/* Changes when the renderer or presentation target is swapped, so cached GPU
 * textures must be re-uploaded in full. */
unsigned yamd_ui_present_serial(const yamd_ui *ui);
/* Window client size in physical pixels, and the current monitor's pixel size. */
int yamd_ui_pixel_size(const yamd_ui *ui, int *width, int *height);
int yamd_ui_client_pixel_size(const yamd_ui *ui, int *width, int *height);
int yamd_ui_monitor_pixel_size(const yamd_ui *ui, int *width, int *height);
/* Offstage software frame for a resize: rasterize at the target size without
 * showing it, then present it synchronously after the window changed size. */
int yamd_ui_set_offstage_size(yamd_ui *ui, int width, int height);
int yamd_ui_offstage_ready(const yamd_ui *ui);
int yamd_ui_present_offstage(yamd_ui *ui);
void yamd_ui_sync_frame(yamd_ui *ui);
int yamd_ui_cover_show(yamd_ui *ui);
int yamd_ui_cover_show_frame(yamd_ui *ui, const void *pixels, int width, int height, int stride);
int yamd_ui_offstage_pixels(const yamd_ui *ui, const void **pixels, int *width, int *height, int *stride);
void yamd_ui_cover_hide(void);
void yamd_ui_update_window(yamd_ui *ui);
int yamd_ui_fullscreen(const yamd_ui *ui);
int yamd_ui_set_always_on_top(yamd_ui *ui, int on);
int yamd_ui_always_on_top(const yamd_ui *ui);

/* --- Interactive diagram board adapter (the only CUI board calls live in ui_cui.c) --- */

typedef struct yamd_ui_board_item {
    int id;
    float x, y, w, h;     /* in/out: current canvas rect (updated when dragged) */
    const char *text;     /* UTF-8 label, '\n' breaks lines */
    float font_size;      /* <=0 defaults to 13pt */
    int shape;            /* core yamd_diag_shape: affects radius/accent tone */
    int is_group_pin;     /* 1: compact subgraph endpoint pill */
    int movable;          /* 1: draggable when opts->allow_move is non-zero */
} yamd_ui_board_item;

typedef struct yamd_ui_board_link {
    int id;
    int from, to;         /* indices into the items array */
    const char *label;    /* single-line midpoint pill, NULL/empty for none */
    int dashed;
    int start_arrow;
    int end_arrow;
} yamd_ui_board_link;

typedef struct yamd_ui_board_opts {
    float width, height;  /* in/out: viewport size in points (<=0 derives from window) */
    float content[4];     /* x, y, w, h content bounds for the fit control */
    float view[3];        /* in/out: pan x, pan y, zoom (zoom <=0 defaults to 1) */
    int fit_requested;    /* in/out: non-zero computes a fit view and resets to 0 */
    int allow_move;       /* 1: nodes may be dragged; 0: read-only pan/zoom */
    int minimap;          /* non-zero shows the minimap */
    float min_zoom, max_zoom; /* <=0 defaults to 0.06 and 4.0 */
} yamd_ui_board_opts;

/* Pure geometry helper: fills out_view[0..2] (pan x, pan y, zoom) so content
 * [x, y, w, h] is centred in a vw x vh viewport with margin, at most 100% zoom,
 * clamped to [min_zoom, max_zoom]. Exported for unit tests. */
void yamd_ui_board_compute_fit(float vw, float vh, const float content[4],
                               float min_zoom, float max_zoom, float out_view[3]);

/* Draws the board with a left-edge zoom/fit rail and updates opts->view and
 * item positions in place. Items and links are re-submitted every frame. */
void yamd_ui_board_draw(yamd_ui *ui, const char *id_str,
                        yamd_ui_board_item *items, int item_count,
                        const yamd_ui_board_link *links, int link_count,
                        yamd_ui_board_opts *opts);

#endif /* YAMD_SHELL_UI_CUI_H */
