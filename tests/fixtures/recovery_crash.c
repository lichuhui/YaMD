/* A real child process for TC-FILE-008: opens a file through the application,
 * makes one edit, runs a frame (which writes the recovery snapshot), then calls
 * _exit(77) without any clean-up or close path. The parent then starts a fresh
 * application on the same config path and file and must find the edit back.
 *
 * Usage: yamd_recovery_crash <config.jsonc> <file> <edit-text>
 */
#include "shell/app.h"

#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#  include <process.h>
#else
#  include <unistd.h>
#endif

int main(int argc, char **argv) {
    yamd_app app;
    yamd_ui *ui;
    char err[256];

    if (argc != 4) {
        fprintf(stderr, "usage: yamd_recovery_crash <config> <file> <text>\n");
        return 2;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s", argv[1]);
    if (!yamd_app_start(&app, argv[2])) {
        fprintf(stderr, "open: %s\n", app.message);
        yamd_app_free(&app);
        return 1;
    }
    ui = yamd_ui_create(800, 600, 1.0f);
    if (!ui) {
        yamd_app_free(&app);
        return 1;
    }
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    yamd_doc_to_end(&app.doc);
    if (!yamd_doc_insert(&app.doc, argv[3], strlen(argv[3]))) {
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        return 1;
    }
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    /* Wait for the background snapshot from the frame above to land, then
     * terminate without app_free, UI destroy or any clean-up. */
    (void)yamd_app_flush_recovery_writes(&app);
    (void)err;
    _exit(77);
}
