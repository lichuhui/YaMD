/* YaMD's entry point. The command line is parsed before any window exists, so
 * `--version` works in a plain process (docs/06 §6.5.1 loop 1) and the window
 * is created only for a real run.
 */
#include "app/cli.h"
#include "core/version.h"
#include "service/process.h"
#include "shell/app.h"
#include "shell/ui_cui.h"
#include "support/log.h"
#include "support/trace.h"

#include <cui/cui.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#  include <shellapi.h>
#endif

typedef struct yamd_run_state {
    yamd_app *app;
    yamd_ui *ui;
    int first_frame;
    int single_instance_server;
    int si_registered;
} yamd_run_state;

/* Title-bar close button, Alt+F4 and OS WM_CLOSE all route through CUI's
 * close interception to the same unsaved prompt policy as Ctrl+W; the loop
 * only stops once app->quit is set. */
static void window_close_request(yamd_run_state *st) {
    if (!st || !st->app) return;
    (void)yamd_app_request_quit(st->app);
}

/* Runs inside cui__app_begin before viewport metrics are read: applies pending
 * enlarge presentation mode + OS fullscreen changes in one clean frame. */
static void window_pre_frame(void *user) {
    yamd_run_state *st = (yamd_run_state *)user;
    if (!st || !st->app || !st->ui) return;
    yamd_shell_enlarge_pre_frame(&st->app->shell, st->ui);
}

/* The window's frame callback. CUI calls it once per frame with the window's
 * own context; the adapter is created on the first call, when the context
 * exists. */
static void window_frame(cui_ctx *ctx, void *user) {
    yamd_run_state *st = (yamd_run_state *)user;
    yamd_shell_command cmd;
    if (!st || !st->app) return;
    if (!st->ui) {
        st->ui = yamd_ui_create_for_ctx(ctx);
        if (!st->ui) {
            cui_app_quit(NULL);
            return;
        }
        cui_app_set_intercept_close(NULL, true);
        cui_app_set_pre_frame(NULL, window_pre_frame, st);
        /* Apply the saved dark/light setting before the very first shell build. */
        yamd_ui_set_dark(st->ui, st->app ? st->app->shell.dark : 0);
    }
    if (st->single_instance_server && !st->si_registered) {
        yamd_process_single_instance_register(cui_app_native_window(NULL));
        st->si_registered = 1;
    }
    if (st->single_instance_server) {
        static char ext_paths[YAMD_OPEN_MAX_FILES][YAMD_OPEN_MAX_PATH];
        int n = yamd_process_single_instance_take(ext_paths, YAMD_OPEN_MAX_FILES);
        int i;
        for (i = 0; i < n; i++) {
            if (!yamd_app_open(st->app, ext_paths[i]))
                yamd_log_write(YAMD_LOG_WARN, "single-instance open failed: %s", st->app->message);
        }
        if (n > 0) yamd_process_bring_window_front(cui_app_native_window(NULL));
    }
    if (cui_app_close_requested(NULL)) window_close_request(st);
    {
        /* The window's placement is session state: capture it each frame so a
         * move or resize restarts the delayed session write. */
        yamd_window_geometry wg;
        if (yamd_ui_window_geometry(st->ui, &wg))
            yamd_app_set_window_geometry(st->app, &wg);
    }
    yamd_trace_begin_frame();
    yamd_trace_mark(YAMD_TRACE_INPUT);
    cmd = yamd_app_frame(st->app, st->ui);
    yamd_trace_mark(YAMD_TRACE_FRAME);
    if (cmd != YAMD_CMD_NONE) (void)yamd_app_command(st->app, cmd);
    /* The title changes with edits, saves, a background save completing and
     * external reloads; keep the window title in step every frame. */
    cui_app_set_title(NULL, yamd_app_title(st->app));
    yamd_trace_end_frame();
    if (st->app && st->app->quit) cui_app_quit(NULL);
}

static int yamd_main(int argc, char **argv) {
    yamd_cli cli = yamd_cli_parse(argc, argv);
    yamd_app app;
    cui_app_desc desc;
    cui_window_placement placement;
    yamd_window_geometry wg;
    yamd_run_state state;

    switch (cli.action) {
    case YAMD_CLI_VERSION:
        printf("%s\n", yamd_version_line());
        return 0;
    case YAMD_CLI_HELP:
        fputs(yamd_cli_usage(), stdout);
        return 0;
    case YAMD_CLI_BAD_ARG:
        fprintf(stderr, "yamd: %s\n", cli.error ? cli.error : "bad argument");
        fputs(yamd_cli_usage(), stderr);
        return 2;
    default:
        break;
    }

#if defined(_WIN32)
    /* Double-clicking an .md file launches `yamd.exe <path>` again. When a primary
     * window already exists, hand the file over to it as a new tab and exit
     * before touching the session file or creating a second window. */
    if (yamd_process_is_forwardable_launch(argc, argv) &&
        yamd_process_forward_open_to_running(argv[1]))
        return 0;
#endif

    yamd_trace_enable(cli.trace != 0);
    yamd_app_init(&app);
    if (!yamd_app_start_mode(&app, cli.path,
                             cli.new_window ? YAMD_START_WINDOW
                                            : cli.new_file ? YAMD_START_NEW
                                                           : (cli.reopen ? YAMD_START_REOPEN
                                                                         : YAMD_START_DEFAULT))) {
        fprintf(stderr, "yamd: %s\n", app.message);
        yamd_app_free(&app);
        return 1;
    }

    memset(&desc, 0, sizeof desc);
    desc.title = yamd_app_title(&app);
    desc.width = 1080;
    desc.height = 720;
    desc.min_width = 800;
    desc.min_height = 600;
    /* No system caption: the shell draws the title bar with cui_title_bar,
     * carrying the menu bar and the window buttons in one 40pt row. */
    desc.custom_title_bar = true;
#if defined(_WIN32) && defined(CUI_D3D12)
    /* Default to Direct3D 12: legacy OpenGL's ICD keeps ~60 MB more private
     * staging memory resident and adds keystroke latency. CUI falls back to
     * OpenGL (then software) if D3D12 is unavailable; an explicit CUI_RENDERER
     * environment variable overrides this default. */
    {
        const char *r = getenv("CUI_RENDERER");
        if (!r || !*r) desc.renderer = CUI_RENDERER_GPU;
    }
#endif
    /* Open where the last session left the window (docs/04 §4.4.8), if a
     * placement was saved; otherwise the system picks the place. */
    memset(&placement, 0, sizeof placement);
    if (yamd_app_window_geometry(&app, &wg) && wg.valid) {
        desc.width = wg.width >= 800 ? wg.width : 800;
        desc.height = wg.height >= 600 ? wg.height : 600;
        placement.x = wg.x;
        placement.y = wg.y;
        placement.width = desc.width;
        placement.height = desc.height;
        placement.state = wg.maximized ? CUI_WINDOW_MAXIMIZED : CUI_WINDOW_NORMAL;
        placement.has_position = wg.has_position != 0;
        desc.placement = &placement;
    }

    memset(&state, 0, sizeof state);
    state.app = &app;
    state.single_instance_server = cli.new_window ? 0 : 1;
    (void)cui_app_run(&desc, window_frame, &state);

    /* The app first: the reading view holds a picture in the window's context,
     * and a CUI texture cannot be destroyed after the context that made it. */
    yamd_app_free(&app);
    if (state.ui) yamd_ui_destroy(state.ui);
    yamd_log_close();
    return 0;
}

#if defined(_WIN32)
/* The process command line is UTF-16. `main` receives it converted through
 * the ANSI code page, so a Chinese file name would arrive as unreadable bytes
 * and fail to open even when the file exists. Read the wide command line and
 * hand every argument to the rest of the program as UTF-8, matching the paths
 * the file picker and the editor produce. */
static int win_utf8_main(int fallback_argc, char **fallback_argv) {
    int argc = 0, i, rc;
    LPWSTR *wargs = CommandLineToArgvW(GetCommandLineW(), &argc);
    char **argv;

    if (!wargs) return yamd_main(fallback_argc, fallback_argv);
    argv = (char **)calloc((size_t)argc + 1u, sizeof *argv);
    if (!argv) {
        LocalFree(wargs);
        return yamd_main(fallback_argc, fallback_argv);
    }
    for (i = 0; i < argc; i++) {
        int n = WideCharToMultiByte(CP_UTF8, 0, wargs[i], -1, NULL, 0, NULL, NULL);
        if (n <= 0) break;
        argv[i] = (char *)malloc((size_t)n);
        if (!argv[i] ||
            WideCharToMultiByte(CP_UTF8, 0, wargs[i], -1, argv[i], n, NULL, NULL) != n)
            break;
    }
    if (i != argc) {
        for (i = 0; i < argc; i++) free(argv[i]);
        free(argv);
        LocalFree(wargs);
        return yamd_main(fallback_argc, fallback_argv);
    }
    argv[argc] = NULL;
    rc = yamd_main(argc, argv);
    for (i = 0; i < argc; i++) free(argv[i]);
    free(argv);
    LocalFree(wargs);
    return rc;
}

int main(int argc, char **argv) { return win_utf8_main(argc, argv); }
#else
int main(int argc, char **argv) { return yamd_main(argc, argv); }
#endif
