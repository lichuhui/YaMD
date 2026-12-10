#include "shell/app.h"
#include "service/file.h"
#include "support/log.h"

#include <stdio.h>
#include <string.h>

void yamd_app_init(yamd_app *app) {
    memset(app, 0, sizeof *app);
    yamd_doc_init(&app->doc);
    yamd_shell_init(&app->shell);
}

void yamd_app_free(yamd_app *app) {
    yamd_doc_free(&app->doc);
}

int yamd_app_start(yamd_app *app, const char *path) {
    char err[256];
    if (!path) {
        yamd_app_title(app);
        return 1;
    }
    if (!yamd_file_open(&app->doc, path, err, sizeof err)) {
        /* A path that does not exist starts a new document there: docs/06
         * TC-FILE-015. The path is kept so that Save writes it. */
        if (yamd_doc_set_path(&app->doc, path)) {
            snprintf(app->message, sizeof app->message, "%s", err);
            yamd_log_write(YAMD_LOG_WARN, "%s", err);
            yamd_app_title(app);
            return 1;
        }
        snprintf(app->message, sizeof app->message, "%s", err);
        return 0;
    }
    yamd_app_title(app);
    return 1;
}

const char *yamd_app_title(yamd_app *app) {
    const char *base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled";
    snprintf(app->title, sizeof app->title, "%s%s - YaMD", base, app->doc.modified ? " *" : "");
    return app->title;
}

/* The editor's route: every event the canvas can use is handled here, and
 * anything it declines falls through to CUI so menus and fields keep working
 * (docs/04 §4.3 step 2). */
static int route_input(void *user, const yamd_ui_event *ev) {
    yamd_app *app = (yamd_app *)user;
    switch (ev->kind) {
    case YAMD_UI_EVENT_KEY:
        if (yamd_editor_key(&app->doc, (yamd_ui_key)ev->key, ev->ctrl, ev->shift, ev->alt)) {
            yamd_app_title(app);
            return 1;
        }
        /* Keys that only move the caret still count as handled when the
         * editor knows them. */
        switch (ev->key) {
        case YAMD_UI_KEY_LEFT:
        case YAMD_UI_KEY_END:
            return 1;
        default:
            return 0;
        }
    case YAMD_UI_EVENT_TEXT:
        if (yamd_editor_text(&app->doc, ev->text, ev->text_len)) {
            yamd_app_title(app);
            return 1;
        }
        return 0;
    default:
        return 0;
    }
}

yamd_shell_command yamd_app_frame(yamd_app *app, yamd_ui *ui) {
    yamd_shell_frame frame;
    yamd_shell_command cmd;
    frame.doc = &app->doc;
    frame.title = yamd_app_title(app);
    cmd = yamd_shell_build(&app->shell, ui, &frame);
    yamd_ui_dispatch(ui, route_input, app);
    return cmd;
}

int yamd_app_command(yamd_app *app, yamd_shell_command cmd) {
    char err[256];
    app->message[0] = '\0';
    switch (cmd) {
    case YAMD_CMD_NONE:
        return 1;
    case YAMD_CMD_SAVE:
        if (!app->doc.path) {
            snprintf(app->message, sizeof app->message, "the document has no path yet");
            return 0;
        }
        if (!yamd_file_save(&app->doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, "%s", err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return 0;
        }
        yamd_app_title(app);
        return 1;
    case YAMD_CMD_TOGGLE_DARK:
        app->shell.dark = !app->shell.dark;
        return 1;
    case YAMD_CMD_EXIT:
        app->quit = 1;
        return 1;
    default:
        /* Commands whose behaviour belongs to a later milestone report it
         * instead of pretending to work. */
        snprintf(app->message, sizeof app->message, "this command arrives in a later milestone");
        return 0;
    }
}
