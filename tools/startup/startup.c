/* Measures the first frame of a real window: from process start to the first
 * frame handed to the system (docs/05 §5.2.4, "外部启动计时脚本").
 *
 * It creates a hidden window, runs until the first frame has been presented,
 * prints the elapsed milliseconds, and quits. The hidden flag keeps the window
 * off screen while still going through window creation and presentation.
 *
 *   yamd_startup --frames 1 [--shown] [--font <path>] [--no-font]
 *
 * --font registers a document font the way the editor does, so the cost of the
 * system CJK font can be measured separately from the cost of the window.
 */
#include <cui/cui.h>
#include <cui/cui_app.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "support/clock.h"

typedef struct startup_state {
    double t0;
    int frames;
    int wanted;
    int shown;
    const char *font;
    int load_font;
    double created;      /* clock value once the window exists */
    double font_ms;      /* time spent loading the font, if any */
} startup_state;

/* The window's frame callback, used with the manual loop so the window's own
 * creation cost can be reported separately from the first frame. */
static void build_frame(cui_ctx *ui, startup_state *st) {
    if (st->frames == 0 && st->load_font && st->font) {
        double f0 = yamd_clock_system();
        cui_font f = cui_font_load_file(ui, st->font);
        st->font_ms = (yamd_clock_system() - f0) * 1e3;
        if (f >= 0) {
            cui_font_add_fallback(ui, CUI_FONT_BODY, f);
            cui_font_add_fallback(ui, CUI_FONT_MEDIUM, f);
        }
    }
    cui_column(ui, .pad = 8, .gap = 4) {
        cui_text_ex(ui, "YaMD startup measurement", NULL);
    }
}

/* Copies `in` to `out` with the escapes JSON needs. A Windows font path is full
 * of backslashes, which are not legal in a JSON string as they stand. */
static void json_escape(char *out, size_t cap, const char *in) {
    size_t used = 0;
    if (!in) in = "";
    for (; *in && used + 2 < cap; in++) {
        unsigned char c = (unsigned char)*in;
        if (c == '"' || c == '\\') {
            out[used++] = '\\';
            out[used++] = (char)c;
        } else if (c == '\n') {
            out[used++] = '\\';
            out[used++] = 'n';
        } else if (c < 0x20) {
            used += (size_t)snprintf(out + used, cap - used, "\\u%04x", c);
        } else {
            out[used++] = (char)c;
        }
    }
    out[used] = '\0';
}

int main(int argc, char **argv) {
    startup_state st;
    cui_app_desc desc;
    int i, software = 0, opengl = 0;

    memset(&st, 0, sizeof st);
    st.wanted = 1;
    st.load_font = 1;
    st.font = NULL;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) st.wanted = atoi(argv[++i]);
        else if (strcmp(argv[i], "--shown") == 0) st.shown = 1;
        else if (strcmp(argv[i], "--no-font") == 0) st.load_font = 0;
        else if (strcmp(argv[i], "--software") == 0) software = 1;
        else if (strcmp(argv[i], "--opengl") == 0) opengl = 1;
        else if (strcmp(argv[i], "--font") == 0 && i + 1 < argc) { st.font = argv[++i]; st.load_font = 1; }
        else {
            fprintf(stderr, "usage: yamd_startup [--frames n] [--shown] [--software] [--font path] [--no-font]\n");
            return 2;
        }
    }
    if (st.load_font && !st.font) {
#if defined(_WIN32)
        st.font = "C:\\Windows\\Fonts\\msyh.ttc";
#else
        st.font = NULL;
        st.load_font = 0;
#endif
    }

    memset(&desc, 0, sizeof desc);
    desc.title = "YaMD startup";
    desc.width = 1080;
    desc.height = 720;
    desc.hidden = st.shown ? 0 : 1;
    /* --software builds the window on the software renderer, --opengl forces
     * the OpenGL one; the default is CUI's automatic choice. Comparing the
     * three separates the renderer's set-up from the rest of window creation. */
    if (software) desc.renderer = CUI_RENDERER_SOFTWARE;
    else if (opengl) desc.renderer = CUI_RENDERER_OPENGL;

    /* The manual loop, so the two halves of start-up are reported apart:
     * creating the window, then the first frame. */
    st.t0 = yamd_clock_system();
    {
        cui_app *app = cui_app_create(&desc);
        if (!app) {
            fprintf(stderr, "cannot create a window\n");
            return 1;
        }
        st.created = yamd_clock_system();
        while (cui_app_frame(app)) {
            build_frame(cui_app_ui(app), &st);
            st.frames++;
            if (st.frames >= st.wanted) {
                double total = (yamd_clock_system() - st.t0) * 1e3;
                double create = (st.created - st.t0) * 1e3;
                char font_json[1024];
                json_escape(font_json, sizeof font_json,
                            st.load_font ? (st.font ? st.font : "(none)") : "(none)");
                printf("{\"frames\":%d,\"shown\":%s,\"font\":\"%s\","
                       "\"window_create_ms\":%.3f,\"font_load_ms\":%.3f,"
                       "\"first_frame_ms\":%.3f}\n",
                       st.frames, st.shown ? "true" : "false", font_json,
                       create, st.font_ms, total);
                fflush(stdout);
                cui_app_quit(app);
                break;
            }
        }
        cui_app_destroy(app);
    }
    return 0;
}
