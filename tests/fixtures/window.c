#include "fixture_window.h"

#include <cui/cui_render.h>

#include <stdlib.h>
#include <string.h>

int yamd_fixture_window_available(void) {
    /* The only honest check: try to make one, and take it down again. */
    cui_app *app = yamd_fixture_window_open("YaMD availability probe", 64, 64);
    if (!app) return 0;
    cui_app_destroy(app);
    return 1;
}

cui_app *yamd_fixture_window_open(const char *title, int width, int height) {
    cui_app_desc desc;
    memset(&desc, 0, sizeof desc);
    desc.title = title ? title : "YaMD test window";
    desc.width = width;
    desc.height = height;
    desc.min_width = 64;
    desc.min_height = 64;
    /* Hidden: the case runs the real loop without showing or taking focus. */
    desc.hidden = true;
    /* As main.c: the app draws its own title bar, so the window has no system
     * caption and the shell's cui_title_bar owns the top row. */
    desc.custom_title_bar = true;
    /* The software renderer, so the case needs no GPU and does not pay for a
     * driver's first OpenGL set-up (docs/verification/m0-report.md §6). The
     * OpenGL path is covered by tools/startup. */
    desc.renderer = CUI_RENDERER_SOFTWARE;
    return cui_app_create(&desc);
}

int yamd_fixture_window_run(const char *title, int width, int height, int frames,
                            yamd_fixture_frame_fn build, void *user) {
    cui_app *app = yamd_fixture_window_open(title, width, height);
    int ran = 0;
    if (!app) return 0;

    /* The manual loop: cui_app_frame advances one frame through the real
     * window, so what a case does here goes through window creation, the
     * platform's queue, the renderer and presentation.
     *
     * A frame with nothing to redraw waits for input, which in a test never
     * comes, so every frame is asked for explicitly. */
    while (ran < frames) {
        cui_ctx *ui = cui_app_ui(app);
        cui_request_redraw(ui);
        if (!cui_app_frame(app)) break;
        if (build) build(ui, user);
        ran++;
    }
    cui_app_destroy(app);
    return ran;
}

int yamd_fixture_window_screenshot(cui_app *app, unsigned char *rgba, int width, int height) {
    if (!app || !rgba) return 0;
    return cui_app_screenshot(app, rgba, width, height) ? 1 : 0;
}

void yamd_fixture_window_pixels(cui_app *app, int *width, int *height) {
    const cui_draw_data *dd;
    if (width) *width = 0;
    if (height) *height = 0;
    if (!app || !cui_app_ui(app)) return;
    dd = cui_get_draw_data(cui_app_ui(app));
    if (!dd) return;
    if (width) *width = dd->width_px;
    if (height) *height = dd->height_px;
}

int yamd_fixture_window_step(cui_app *app, int frames, yamd_fixture_frame_fn build, void *user) {
    int ran = 0;
    if (!app) return 0;
    while (ran < frames) {
        cui_ctx *ui = cui_app_ui(app);
        cui_request_redraw(ui);
        if (!cui_app_frame(app)) break;
        if (build) build(ui, user);
        ran++;
    }
    return ran;
}

int yamd_fixture_window_is_software(cui_app *app) {
    if (!app) return 0;
    return cui_app_is_software(app) ? 1 : 0;
}
