/* YaMD's entry point. The command line is parsed before any window exists, so
 * `--version` works in a plain process (docs/06 §6.5.1 loop 1) and the window
 * is created only for a real run.
 */
#include "app/cli.h"
#include "core/version.h"
#include "shell/app.h"
#include "shell/ui_cui.h"
#include "support/log.h"
#include "support/trace.h"

#include <cui/cui.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct yamd_run_state {
    yamd_app *app;
    yamd_ui *ui;
    int first_frame;
} yamd_run_state;

/* The window's frame callback. CUI calls it once per frame with the window's
 * own context; the adapter is created on the first call, when the context
 * exists. */
static void window_frame(cui_ctx *ctx, void *user) {
    yamd_run_state *st = (yamd_run_state *)user;
    yamd_shell_command cmd;
    if (!st->ui) {
        st->ui = yamd_ui_create_for_ctx(ctx);
        if (!st->ui) {
            cui_app_quit(NULL);
            return;
        }
    }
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
    if (st->app->quit) cui_app_quit(NULL);
}

int main(int argc, char **argv) {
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
    (void)cui_app_run(&desc, window_frame, &state);

    /* The app first: the reading view holds a picture in the window's context,
     * and a CUI texture cannot be destroyed after the context that made it. */
    yamd_app_free(&app);
    if (state.ui) yamd_ui_destroy(state.ui);
    yamd_log_close();
    return 0;
}
