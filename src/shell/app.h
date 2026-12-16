/* The application object: the open documents, the window title and the frame
 * callback (docs/04 §4.2 `app`). M0 holds one document; M5 grows this into the
 * tab set and the session.
 */
#ifndef YAMD_SHELL_APP_H
#define YAMD_SHELL_APP_H

#include "core/doc.h"
#include "core/font_chain.h"
#include "core/font_file.h"
#include "service/settings.h"
#include "shell/shell.h"
#include "shell/ui_cui.h"

typedef struct yamd_app {
    yamd_doc doc;
    yamd_shell shell;
    /* The faces the reading view draws with. The app owns them: a chain borrows
     * its faces, and a borrowed face with no owner is a leak with extra steps. */
    yamd_face *view_face;
    yamd_font_chain *view_fonts;
    char title[512];
    int quit;
    int trace;
    char message[256];   /* the status message of the last failed action */
    /* The user's image settings and the config.jsonc they are saved to. */
    yamd_settings settings;
    char settings_path[1024];
    /* The adapter of the last frame, borrowed: commands that need the context
     * (the clipboard) run after the frame returned, while the window is still
     * in it. NULL before the first frame. */
    yamd_ui *ui;
    /* External-change poll (docs/03 §3.9.10): the file is checked every two
     * seconds on the shared clock, so tests can advance it by hand. */
    double external_check_at;
    int external_check_armed;
    /* Recovery snapshots and timed autosave (docs/03 §3.9.9). The recovery
     * directory is derived from settings_path; a blank settings_path disables
     * both. `recovery_key` is the original path string the active snapshot was
     * filed under ("" for an untitled document). */
    char recovery_dir[1024];
    char recovery_key[1024];
    int snapshot_active;
    int snapshot_armed;
    double snapshot_next_at;
    int autosave_armed;
    double autosave_next_at;
    int recovered;       /* the buffer came from a recovery snapshot */
} yamd_app;

void yamd_app_init(yamd_app *app);
void yamd_app_free(yamd_app *app);

/* Loads the system font the reading view draws with, if this machine has one.
 * Returns the path it took, or NULL: a machine with no font still opens
 * documents, it just draws surfaces and no glyphs. */
const char *yamd_app_load_fonts(yamd_app *app);

/* Loads the file named on the command line, or starts an empty document. */
int yamd_app_start(yamd_app *app, const char *path);

/* One frame of a real window: builds the shell, applies the keyboard, and
 * returns the command the user chose. */
yamd_shell_command yamd_app_frame(yamd_app *app, yamd_ui *ui);

/* Carries out a command. Returns false when the command could not be done,
 * with `app->message` set. */
int yamd_app_command(yamd_app *app, yamd_shell_command cmd);

/* The window title: the file's base name plus the modified mark. */
const char *yamd_app_title(yamd_app *app);

#endif /* YAMD_SHELL_APP_H */
