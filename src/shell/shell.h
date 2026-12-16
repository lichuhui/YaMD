/* The window's frame: menu bar, tab strip, editing canvas and status bar
 * (docs/03 §3.2, §3.3). Every region here is a CUI component; what YaMD owns
 * is the content and the commands behind them.
 */
#ifndef YAMD_SHELL_SHELL_H
#define YAMD_SHELL_SHELL_H

#include "core/cmd.h"
#include "core/doc.h"
#include "shell/doc_view.h"
#include "shell/editor_view.h"
#include "shell/ui_cui.h"

/* What the user chose in the external-change conflict dialog (docs/03 §3.9.10).
 * The shell only reports the choice; the app performs the save, reload or
 * copy on the frame after the button is pressed. */
typedef enum yamd_conflict_choice {
    YAMD_CONFLICT_NONE = 0,
    YAMD_CONFLICT_KEEP_MINE,    /* keep my edits and overwrite the file */
    YAMD_CONFLICT_RELOAD_DISK,  /* discard my edits and reload the disk version */
    YAMD_CONFLICT_SAVE_COPY     /* save my edits as a separate copy */
} yamd_conflict_choice;

/* What the user chose in the close-unsaved dialog (docs/03 §3.9.12): a tab
 * with unsaved changes asks whether to save before closing. */
typedef enum yamd_close_choice {
    YAMD_CLOSE_NONE = 0,
    YAMD_CLOSE_SAVE,
    YAMD_CLOSE_DISCARD,
    YAMD_CLOSE_CANCEL
} yamd_close_choice;

#define YAMD_SHELL_MAX_TABS 64

/* One entry of the document tab strip. The title is passed to CUI whole: the
 * app appends a "##tab<id>" key so two documents with the same base name keep
 * their own tab state while the caption shows only the name. */
typedef struct yamd_shell_tab {
    const char *title;
    int dirty;
} yamd_shell_tab;

typedef struct yamd_shell {
    yamd_editor_view editor;
    /* The document laid out and painted, not its source. It paints into the
     * same canvas the source view does; `render` picks which one runs.
     *
     * Both are editing views: the source view shows the bytes a caret moves
     * through, the rendered one shows the atoms they belong to. Which is why
     * the rendered view is where the caret has to be mapped back onto the
     * source - and why the source view is kept rather than replaced. */
    yamd_doc_view view;
    int render;
    int dark;
    /* What the last frame laid out, for the tests and the report. */
    float canvas_x, canvas_y, canvas_w, canvas_h;
    uint32_t canvas_id;   /* CUI id of the editing canvas, for focus/IME checks */
    int frames_built;
    /* Where the last click landed, in source bytes, for the app to apply: the
     * frame's document is const, and the caret belongs to the document, so the
     * shell says where and the app moves it.
     *
     * A press sets both ends (a double press sets them to the word's ends); a
     * drag moves only the caret, so `click_set_anchor` says which. */
    size_t click_offset;
    size_t click_anchor;
    int click_pending;
    int click_set_anchor;
    /* The button held down, for a drag: where it came down and whether the
     * pointer has moved since (CUI reports a click on release, a press while
     * held). And the previous click, for telling a double click from two. */
    int press_active;
    int press_moved;
    size_t press_offset;
    double last_click_time;
    float last_click_x, last_click_y;
    int have_click;
    /* A click on a task checkbox: the marker byte to toggle and a pending flag
     * the app drains after the frame (a click is not a caret placement). */
    size_t task_toggle_at;
    int task_toggle_pending;
    /* Image settings in the View menu: the modal folder picker is owned by the
     * shell; the chosen path is handed to the app as YAMD_CMD_SET_CACHE_DIR. */
    bool cache_picker_open;
    char cache_picker_start[1024];
    char pending_cache_dir[1024];
    int cache_dir_pending;
    /* Where the last right click landed and which context kind its block
     * offers: the context menu is generated from the command table filtered by
     * this kind, and the menu is open across frames, so the kind has to be
     * remembered while CUI keeps the popup. */
    size_t context_offset;
    yamd_cmd_context context_kind;
    /* Modal dialog for a save that found the file changed on disk while the
     * document has unsaved edits. `conflict_choice` is set once by a button
     * and drained by the app after the frame. */
    bool conflict_open;
    yamd_conflict_choice conflict_choice;
    /* Tab strip results drained by the app after the frame: selection and
     * close requests from clicking/keys/Ctrl+W, and the pending close prompt.
     * -1 means "nothing requested this frame". */
    int tab_select_request;
    int tab_close_request;
    int tab_move_from;
    int tab_move_to;
    bool close_prompt_open;
    yamd_close_choice close_choice;
} yamd_shell;

typedef struct yamd_shell_frame {
    const yamd_doc *doc;
    const char *title;      /* the window title: the file's base name */
    const char *status;     /* last action notice shown in the status bar, or NULL */
    const yamd_shell_tab *tabs; /* the open documents, or NULL for one implicit tab */
    int tab_count;
    int active_tab;
} yamd_shell_frame;

void yamd_shell_init(yamd_shell *shell);
void yamd_shell_free(yamd_shell *shell);

/* The faces the reading view draws with. Borrowed; NULL draws no glyphs. */
void yamd_shell_set_fonts(yamd_shell *shell, const struct yamd_font_chain *fonts);

/* Builds one frame. Returns the command the user asked for this frame, or
 * YAMD_CMD_NONE. */
yamd_shell_command yamd_shell_build(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame);

#endif /* YAMD_SHELL_SHELL_H */
