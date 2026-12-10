/* Ad-hoc probe: where does a real hidden window hang? */
#include <cui/cui.h>
#include <cui/cui_app.h>
#include <cui/cui_render.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void paint(cui_ctx *ctx, cui_rect rect, void *user) {
    (void)user;
    cui_draw_rect(ctx, rect, CUI_CORNERS(0), CUI_RGB(0xC81EA0));
}

int main(void) {
    cui_app_desc desc;
    cui_app *app;
    unsigned char *px;
    int frames = 0, i, w = 0, h = 0, found = 0;

    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&desc, 0, sizeof desc);
    desc.title = "probe";
    desc.width = 200;
    desc.height = 150;
    desc.min_width = 64;
    desc.min_height = 64;
    desc.hidden = true;
    desc.renderer = CUI_RENDERER_SOFTWARE;

    printf("step: create\n");
    app = cui_app_create(&desc);
    if (!app) { printf("no window\n"); return 1; }
    printf("step: created, software=%d\n", cui_app_is_software(app) ? 1 : 0);

    for (i = 0; i < 3; i++) {
        cui_canvas_opts opts;
        printf("step: frame %d begin\n", i);
        if (!cui_app_frame(app)) { printf("step: frame returned false\n"); break; }
        opts.focusable = false;
        opts.component_input = false;
        (void)cui_canvas_ex(cui_app_ui(app), "probe", CUI_FILL, CUI_FILL, paint, NULL, 0, &opts);
        frames++;
        printf("step: frame %d end\n", i);
    }
    printf("step: frames=%d\n", frames);

    {
        const cui_draw_data *dd = cui_get_draw_data(cui_app_ui(app));
        printf("step: draw data %p\n", (const void *)dd);
        if (dd) {
            w = dd->width_px;
            h = dd->height_px;
            printf("step: pixels %dx%d\n", w, h);
        }
    }

    if (w > 0 && h > 0) {
        px = (unsigned char *)calloc((size_t)w * (size_t)h * 4u, 1);
        printf("step: screenshot\n");
        {
            int ok = cui_app_screenshot(app, px, w, h) ? 1 : 0;
            printf("step: screenshot=%d\n", ok);
            if (ok) {
                for (i = 0; i < w * h; i++)
                    if (px[i * 4] == 0xC8 && px[i * 4 + 1] == 0x1E && px[i * 4 + 2] == 0xA0) found++;
                printf("step: found=%d\n", found);
            }
        }
        free(px);
    }
    printf("step: destroy\n");
    cui_app_destroy(app);
    printf("step: done\n");
    return 0;
}
