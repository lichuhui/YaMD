/* The application object: the open documents, the window title and the frame
 * callback (docs/04 §4.2 `app`). M0 holds one document; M5 grows this into the
 * tab set and the session.
 */
#ifndef YAMD_SHELL_APP_H
#define YAMD_SHELL_APP_H

#include "core/doc.h"
#include "core/font_chain.h"
#include "core/font_file.h"
#include "service/export_external.h"
#include "service/fileops.h"
#include "service/recent_files.h"
#include "service/session.h"
#include "service/settings.h"
#include "service/update.h"
#include "service/workspace.h"
#include "shell/shell.h"
#include "shell/ui_cui.h"

#define YAMD_APP_MAX_TABS 32
#define YAMD_APP_MAX_CLOSED 16

/* One open document's state. The active tab's document lives in yamd_app.doc
 * (so every existing command and view keeps its single-document path); an
 * inactive tab keeps its document here, and the active slot's doc is an empty
 * placeholder. Switching swaps the document with that placeholder and copies
 * the per-document file-state fields below between here and the app. */
typedef struct yamd_app_tab {
    yamd_doc doc;
    char recovery_key[1024];
    int snapshot_active;
    int snapshot_armed;
    double snapshot_next_at;
    int autosave_armed;
    double autosave_next_at;
    double external_check_at;
    int external_check_armed;
    int recovered;
    double view_scroll;   /* rendered view offset, in points */
    float editor_scroll;  /* source view offset, in points */
    unsigned id;          /* stable suffix for the CUI tab title key */
} yamd_app_tab;

/* Platform seam for pasting an image from the system clipboard (FR-IMG-001).
 * Returns 1 and a malloc'd byte buffer when the clipboard holds a picture;
 * `name` receives an optional suggested base name (e.g. "clipboard.png"). */
typedef int (*yamd_clipboard_image_fn)(void *user, unsigned char **data, size_t *len,
                                       char *name, size_t name_cap);

/* Seam for the external image upload command (FR-IMG-008, NFR-SEC-003). Runs
 * `command` with `path` as its argument and writes the returned address to
 * `out`; returns 0 on success. Tests replace the real process with a stub. */
typedef int (*yamd_upload_run_fn)(void *user, const char *command, const char *path, char *out,
                                  size_t out_cap, char *err, size_t err_cap);

struct yamd_upload_job;
struct yamd_export_job;
struct yamd_spell;

/* Seam for the background export worker's cancel hook (TC-IO-013). The worker
 * calls it after rendering the document and before writing; a non-zero answer
 * cancels the export without touching the target file. Tests use it to hold
 * an export mid-flight and to cancel deterministically. */
typedef int (*yamd_export_gate_fn)(void *user);

/* Seam for launching the downloaded update installer (FR-SYS-005). The real
 * helper waits for this process to exit, installs silently and reopens the
 * installed copy; tests replace it with a stub. Returns non-zero once the
 * helper runs. */
typedef int (*yamd_update_apply_fn)(void *user, const char *installer, char *err, size_t err_cap);

typedef struct yamd_app {
    yamd_doc doc;
    yamd_shell shell;
    /* The faces the reading view draws with. The app owns them: a chain borrows
     * its faces, and a borrowed face with no owner is a leak with extra steps. */
    yamd_face *view_face;
    yamd_face *view_fallback_face; /* default CJK face behind a chosen Latin family */
    yamd_face *view_korean_face;   /* Hangul/Jamo fallback behind Latin and Chinese faces */
    yamd_face *view_emoji_face;
    yamd_font_chain *view_fonts;
    char view_font_choice[YAMD_FONT_FAMILY_MAX];
    char title[512];
    int quit;
    int trace;
    int dark_synced; /* last shell.dark value pushed to CUI theme (-1 = never) */
    char message[256];   /* the status message of the last failed action */
    /* The user's image settings and the config.jsonc they are saved to. */
    yamd_settings settings;
    char settings_path[1024];
    /* Spell checker (FR-FIND-005): owned here, borrowed by the reading view.
     * Reloaded when config.jsonc loads or Preferences Save changes the
     * dictionary; learned words go to <config dir>/spell-learned.txt. */
    struct yamd_spell *spell;
    int spell_loaded;
    /* Address returned by the most recent successful Test upload (FR-IMG-008);
     * empty until one succeeds and cleared when a new test starts. */
    char last_upload_url[1024];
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
    /* Tabs (docs/06 §6.5.6 loops 10-11, FR-FILE-015). tab_count is always at
     * least one: closing the last tab leaves a fresh untitled one. */
    yamd_app_tab tabs[YAMD_APP_MAX_TABS];
    int tab_count;
    int active_tab;
    unsigned next_tab_id;
    int close_pending_tab;   /* tab the close prompt is about, or -1 */
    int quit_requested;      /* window close / File>Exit asked to quit */
    int close_for_quit;      /* active close prompt belongs to window quit */
    int close_save_after_index; /* tab that opened Save As from a close prompt (-1) */
    int close_save_was_quit; /* resume window quit once that Save As succeeds */
    int quit_cursor;         /* next tab index to inspect during a window quit */
    int started;             /* yamd_app_start ran; app_free may save the session */
    char session_path[1024]; /* <config dir>/session, "" when disabled */
    /* Session fields beyond tabs (docs/04 §4.4.8): the window's place/size
     * and the sidebar state. They are restored before the window is created
     * and captured from the backend while it runs. */
    yamd_window_geometry window;
    yamd_sidebar_state sidebar;
    /* Delayed background session writes: a frame-based debounce on the shared
     * clock submits a snapshot to the writer thread after changes stop for a
     * couple of seconds; exit flushes synchronously. */
    yamd_session_writer *session_writer;
    unsigned long long session_sig;
    double session_due_at;
    int session_seen;
    int session_dirty;
    /* Open folder for the sidebar panels (docs/04 §4.4.8), refreshed every
     * two seconds while a file panel is visible; files opened from a panel or
     * result and a jump waiting for the next paint. */
    yamd_workspace workspace;
    double workspace_check_at;
    int workspace_check_armed;
    int jump_pending;
    size_t jump_offset;
    /* Recently closed tab paths for Reopen closed tab (Ctrl+Shift+T, FR-FILE-001):
     * a stack, newest at closed_count - 1. Only tabs that had a path are kept. */
    char closed_paths[YAMD_APP_MAX_CLOSED][1024];
    int closed_count;
    /* New Window (FR-FILE-016) starts another copy of the program; file tree
     * operations (FR-FILE-012) also reveal in the file manager and undo the
     * last reversible operation. Tests replace the platform launchers through
     * the setters so a headless run never starts a real process. */
    int (*window_spawn)(void *user, const char *path, char *err, size_t err_cap);
    void *window_spawn_user;
    int (*reveal_fn)(void *user, const char *path, char *err, size_t err_cap);
    void *reveal_user;
    char trash_dir[1024];
    struct yamd_recovery_writer *recovery_writer; /* background snapshots (NFR-PERF-034) */
    /* Background save for large documents (NFR-PERF-033): the frame encodes
     * and submits; the worker writes, flushes and replaces; the next frame
     * poll clears the modified flag when no newer edit arrived meanwhile. */
    struct yamd_save_writer *save_writer;
    struct {
        int active;
        unsigned tab_id;
        unsigned revision;
        char path[1024];
    } save_pending;
    int save_last_ok;
    /* Background work (directory scan; the shell owns search and quick-open
     * jobs on its own queue): app->tasks runs the workspace scan and polls the
     * result each frame; `ws_job` is the latest scan (stale ones are dropped). */
    struct yamd_task_queue *tasks;
    /* FR-MD-026 `[[` candidate index (own task queue, never app->tasks). */
    struct yamd_wiki_index *wiki_index;
struct yamd_backlink_index *backlinks;
struct yamd_backlink_item *bl_items;
int bl_count, bl_total;
char bl_target[1024];
unsigned long long bl_index_serial;
unsigned bl_doc_revision;
int bl_cache_valid;
double bl_panel_due;
int bl_panel_open;
    char wiki_index_root[1024];
    int wiki_dismissed;
    /* FR-CMD-006 slash-menu session identity */
    int slash_session_tab;
    unsigned slash_session_id;
    size_t slash_session_slash;
    size_t wiki_dismissed_start;
    double wiki_rescan_due;
    struct yamd_ws_job *ws_job;
    struct {
        int valid;
        int kind;      /* yamd_fsop_kind of the last reversible operation */
        char from[1024];
        char to[1024];
    } fs_undo;
    /* Image workflows (FR-IMG-001/005/008, M6 loops 11-15). */
    yamd_clipboard_image_fn clipboard_image;
    void *clipboard_image_user;
    yamd_upload_run_fn upload_run;
    void *upload_run_user;
    /* Upload waiting for the first-run command confirmation: 1 = upload all
     * local images, 2 = insert an image using the upload rule. */
    int upload_pending_kind;
    char upload_pending_path[1024];
    char upload_pending_alt[256];
    /* Background upload jobs (FR-IMG-008, docs/03 §3.9.13): the worker queue
     * runs each unique local image's upload command; the app polls finished
     * jobs at the start of every frame and replaces the document's local
     * destinations with the returned addresses. `upload_job` is the one
     * active job (also shown in the status bar with its progress). */
    struct yamd_task_queue *upload_tasks;
    struct yamd_upload_job *upload_job;
    /* Background export jobs (FR-IO-002, docs/03 §3.9.11): the worker renders
     * the HTML document from a text snapshot and writes it atomically while
     * the UI shows progress and a Cancel export item; `export_job` is the one
     * active job. The gate seam runs on the worker after rendering. */
    struct yamd_task_queue *export_tasks;
    struct yamd_export_job *export_job;
    yamd_export_gate_fn export_gate;
    void *export_gate_user;
    /* In-app updates (FR-SYS-005): the worker queue runs release checks and
     * installer downloads; `update_job` is the one active job. The net and
     * apply seams replace the network and the installer helper in tests. */
    struct yamd_task_queue *update_tasks;
    struct yamd_update_job *update_job;
    yamd_update_get_fn update_get;
    void *update_get_user;
    yamd_update_apply_fn update_apply;
    void *update_apply_user;
    yamd_update_info update_release; /* newest release found by the last check */
    char update_installer[1024];     /* verified installer waiting for a restart */
    int update_notify_pending;       /* announcement waits for other modals to close */
    int update_auto_checked;         /* the startup check has been considered */
    /* External command export (FR-IO-007, NFR-SEC-003): the prepared job
     * waits here while the first-run confirmation dialog is open; the runner
     * seam replaces the real process in tests. */
    struct yamd_export_job *external_pending_job;
    yamd_external_run_fn external_run;
    void *external_run_user;
    /* FR-FILE-018: recent documents list and pin/history settings. */
    yamd_recent_files recent;
} yamd_app;

void yamd_app_init(yamd_app *app);
void yamd_app_free(yamd_app *app);
void yamd_app_backlinks_refresh(yamd_app *app, int force);
void yamd_app_backlinks_flush(yamd_app *app);

/* Loads the system font the reading view draws with, if this machine has one.
 * Returns the path it took, or NULL: a machine with no font still opens
 * documents, it just draws surfaces and no glyphs. */
const char *yamd_app_load_fonts(yamd_app *app);

/* How the application opens: normally (restoring the saved session when no
 * path is given), as a fresh untitled document (`--new`, skipping the session
 * and recovery), or reopening a named file from disk (`--reopen-file`,
 * skipping its recovery snapshot). */
typedef enum yamd_start_mode {
    YAMD_START_DEFAULT = 0,
    YAMD_START_NEW,
    YAMD_START_REOPEN,
    YAMD_START_WINDOW  /* --new-window: fresh window, the session file is not touched */
} yamd_start_mode;

/* Loads the file named on the command line, or starts an empty document. */
int yamd_app_start(yamd_app *app, const char *path);
int yamd_app_start_mode(yamd_app *app, const char *path, yamd_start_mode mode);

/* One frame of a real window: builds the shell, applies the keyboard, and
 * returns the command the user chose. */
yamd_shell_command yamd_app_frame(yamd_app *app, yamd_ui *ui);

/* Carries out a command. Returns false when the command could not be done,
 * with `app->message` set. */
int yamd_app_command(yamd_app *app, yamd_shell_command cmd);

/* True when `cmd` must keep the multi-caret set intact (undo, paste, save,
 * view toggles...). Commands outside the whitelist collapse to the primary
 * caret before they run. */
int yamd_app_command_preserves_multi(yamd_command cmd);

/* Rebuilds the in-document find match list for `app->shell.find_query` and
 * current options. `mode`: 0 refresh list only (keep index clamped, do not
 * touch doc caret/selection), 1 select first match, 2 next match (wraps),
 * 3 previous match (wraps). Selection places caret/anchor on the match so
 * markers expand and the view scrolls it into view. */
void yamd_app_find_refresh(yamd_app *app, int mode);

/* Save As: writes the active document to `path` and makes that path the
 * document's path (title, identity, saved state, recovery snapshot). Returns 1
 * on success, 0 with `app->message` set. */
int yamd_app_save_as(yamd_app *app, const char *path);

/* Exports the active document as HTML to `path` (FR-IO-002, File > Export)
 * synchronously, using the saved last-export options with any front matter
 * overrides (FR-IO-011). Uses the document base name without extension as the
 * HTML title; the document itself is left untouched. */
int yamd_app_export_html(yamd_app *app, const char *path);

/* Background export status (docs/03 §3.9.11): returns 1 while a job runs and
 * fills the progress (0..100) and the target file's base name when the
 * pointers are non-NULL; 0 when idle. */
int yamd_app_export_progress(const yamd_app *app, int *progress, const char **name);
/* Asks the running export to stop; the worker aborts before writing and
 * leaves the target untouched. Returns 1 when a job was running. */
int yamd_app_cancel_export(yamd_app *app);
/* Waits for the running export to finish and applies its result (used by
 * tests and shutdown paths). */
void yamd_app_flush_export(yamd_app *app);
/* Installs the test gate called by the export worker after rendering. */
void yamd_app_set_export_gate(yamd_app *app, yamd_export_gate_fn fn, void *user);

/* In-app updates (FR-SYS-005): replace the network getter for checks and
 * downloads, replace the installer launcher, and wait for the active update
 * job and apply its result (tests and shutdown paths). */
void yamd_app_set_update_net(yamd_app *app, yamd_update_get_fn fn, void *user);
void yamd_app_set_update_apply(yamd_app *app, yamd_update_apply_fn fn, void *user);
void yamd_app_flush_update(yamd_app *app);

/* The window title: the file's base name plus the modified mark. */
const char *yamd_app_title(yamd_app *app);

/* Tabs. `yamd_app_open` opens `path` in a new tab (or switches to the tab that
 * already has that path); a NULL path opens an untitled tab. Returns 1 on
 * success, 0 with `app->message` set. */
int yamd_app_remote_images_active(const yamd_app *app);
int yamd_app_open(yamd_app *app, const char *path);
int yamd_app_select_tab(yamd_app *app, int index);
/* Moves the tab at `from` to position `to` (drag reordering). Everything the
 * tab owns moves with it: its document, its recovery/autosave/external-check
 * state, its scroll offsets and its stable tab id. The active slot's new
 * position is tracked with the same rule CUI uses for its selection; the
 * active document itself stays in app->doc. Returns 1 on success (including
 * a no-op move to the same index), 0 on an invalid index. */
int yamd_app_move_tab(yamd_app *app, int from, int to);
/* Asks to close a tab: a clean tab closes now and returns 1; a tab with
 * unsaved changes opens the shell's close prompt and returns 0 until the user
 * chooses Save / Don't Save / Cancel. */
int yamd_app_request_close_tab(yamd_app *app, int index);
/* Asks to close the window: every modified tab gets the same Save / Don't Save
 * prompt, one after another. Cancel (or a failed save) stops the quit. */
int yamd_app_request_quit(yamd_app *app);
int yamd_app_tab_count(const yamd_app *app);
int yamd_app_active_tab(const yamd_app *app);

/* Writes the session file immediately (paths of tabs that have one, active
 * tab, each view's scroll offset, window placement and sidebar state). Waits
 * for any background write first; called on exit; exposed for tests. Returns
 * 1 when written or disabled, 0 on a write failure. */
int yamd_app_save_session(yamd_app *app);

/* The window placement, restored from the session or captured from the
 * backend. `yamd_app_set_window_geometry` updates the saved state; returns 1
 * when a placement is available. */
int yamd_app_window_geometry(const yamd_app *app, yamd_window_geometry *out);
void yamd_app_set_window_geometry(yamd_app *app, const yamd_window_geometry *geom);

/* Sidebar state (visible, width ratio, panel) saved with the session. */
void yamd_app_set_sidebar(yamd_app *app, int visible, float ratio, int panel);
const yamd_sidebar_state *yamd_app_sidebar(const yamd_app *app);

/* Waits for queued background session writes to finish. Returns 1 when the
 * last write succeeded (or there was nothing to write), 0 on failure. */
int yamd_app_flush_session_writes(yamd_app *app);

/* Waits for queued background recovery snapshots to finish (NFR-PERF-034):
 * app_free calls it, tests and the crash fixture call it before checking or
 * dying. Returns 1 when the last write succeeded (or there was none). */
int yamd_app_flush_recovery_writes(yamd_app *app);

/* Waits for a background save (large documents, NFR-PERF-033) to finish and
 * applies its result (modified flag, identity, message). app_free calls it;
 * tests call it after Save. Returns 1 when the last save succeeded (or there
 * was none), 0 on failure or while a save is still pending. */
int yamd_app_flush_save_writes(yamd_app *app);

/* Waits for background work (workspace scan and the shell's search/quick-open
 * jobs) and applies the finished results. Tests call it before asserting on
 * scanned trees, search results or the quick-open list. */
void yamd_app_flush_tasks(yamd_app *app);

/* Replaces the launcher used by New Window (FR-FILE-016 / FR-FILE-012 "Open in
 * new window"): `fn` starts the new window process (opening `path` when it is
 * not NULL) and returns 1, or 0 with `err` filled. Passing NULL restores the
 * platform launcher (a new process running this executable). */
typedef int (*yamd_window_spawn_fn)(void *user, const char *path, char *err, size_t err_cap);
void yamd_app_set_window_spawner(yamd_app *app, yamd_window_spawn_fn fn, void *user);

/* Replaces the platform "reveal in file manager" launcher for tests. */
typedef int (*yamd_reveal_fn)(void *user, const char *path, char *err, size_t err_cap);
void yamd_app_set_reveal_launcher(yamd_app *app, yamd_reveal_fn fn, void *user);

/* Image insertion and management (FR-IMG-001/002/005/007/008): the system
 * clipboard image hook and the upload command runner are platform seams that
 * tests replace; the functions insert a picture at the caret with the
 * configured rule (relative path into the configured folder, keep in place or
 * upload), upload every local image reference in the active document, and
 * rewrite references after an image file is renamed or moved. They return 1 on
 * success (0 on failure with app->message set). */
void yamd_app_set_clipboard_image(yamd_app *app, yamd_clipboard_image_fn fn, void *user);
void yamd_app_set_upload_runner(yamd_app *app, yamd_upload_run_fn fn, void *user);
/* Replaces the process runner used by the external command export (FR-IO-007)
 * for tests; NULL restores the real process runner. */
void yamd_app_set_external_runner(yamd_app *app, yamd_external_run_fn fn, void *user);
int yamd_app_insert_image_file(yamd_app *app, const char *path);
int yamd_app_insert_image_bytes(yamd_app *app, const unsigned char *data, size_t len,
                                const char *name_hint);
int yamd_app_upload_images(yamd_app *app);
int yamd_app_update_image_refs(yamd_app *app, const char *old_path, const char *new_path);

/* Background upload state (FR-IMG-008): returns 1 while a job is active and
 * fills the finished / total file counts (0 each when idle). Cancel asks the
 * worker to stop after the command in flight returns; its result is discarded
 * and the document stays unchanged. Flush waits for the worker and applies the
 * result now (tests and exit). */
int yamd_app_upload_progress(const yamd_app *app, int *done, int *total);
int yamd_app_cancel_upload(yamd_app *app);
void yamd_app_flush_upload(yamd_app *app);
/* The address returned by the last successful Test upload, or "" when none
 * has succeeded yet (FR-IMG-008 "测试上传"). */
const char *yamd_app_last_upload_url(const yamd_app *app);

/* File tree operations (FR-FILE-012): `kind` with `target` (a folder for
 * NEW_FILE/NEW_FOLDER, the entry otherwise; NULL falls back to the active
 * document or workspace root as noted in the header of the implementation) and
 * `name` for NEW_FILE/NEW_FOLDER/RENAME. Returns 1 on success, 0 with
 * `app->message` set. Reversible operations are remembered for
 * `yamd_app_fs_undo`. */
int yamd_app_fs_operation(yamd_app *app, yamd_fsop_kind kind, const char *target,
                          const char *name);
int yamd_app_fs_undo(yamd_app *app);
int yamd_app_open_in_new_window(yamd_app *app, const char *path);
int yamd_app_reveal_in_file_manager(yamd_app *app, const char *path);

#endif /* YAMD_SHELL_APP_H */
