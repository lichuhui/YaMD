/* The window's frame: menu bar, tab strip, editing canvas and status bar
 * (docs/03 §3.2, §3.3). Every region here is a CUI component; what YaMD owns
 * is the content and the commands behind them.
 */
#ifndef YAMD_SHELL_SHELL_H
#define YAMD_SHELL_SHELL_H

#include "core/doc.h"
#include "shell/doc_view.h"
#include "shell/editor_view.h"
#include "shell/ui_cui.h"

typedef enum yamd_shell_command {
    YAMD_CMD_NONE = 0,
    YAMD_CMD_NEW,
    YAMD_CMD_OPEN,
    YAMD_CMD_SAVE,
    YAMD_CMD_SAVE_AS,
    YAMD_CMD_EXIT,
    YAMD_CMD_UNDO,
    YAMD_CMD_REDO,
    YAMD_CMD_CUT,
    YAMD_CMD_COPY,
    YAMD_CMD_PASTE,
    YAMD_CMD_FIND,
    YAMD_CMD_SOURCE_MODE,
    YAMD_CMD_TOGGLE_DARK,
    YAMD_CMD_TOGGLE_REMOTE_IMAGES,
    YAMD_CMD_SET_CACHE_DIR,
    YAMD_CMD_ABOUT,
    /* Style commands (docs/03 3.7 "格式" and "段落"): inline toggles and the
     * block heading levels. HEADING_1..HEADING_6 are contiguous, in order, so
     * the command table can map them to a level with one subtraction. */
    YAMD_CMD_BOLD,
    YAMD_CMD_ITALIC,
    YAMD_CMD_STRIKE,
    YAMD_CMD_CODE,
    YAMD_CMD_LINK,
    YAMD_CMD_PARAGRAPH,
    YAMD_CMD_HEADING_1,
    YAMD_CMD_HEADING_2,
    YAMD_CMD_HEADING_3,
    YAMD_CMD_HEADING_4,
    YAMD_CMD_HEADING_5,
    YAMD_CMD_HEADING_6
} yamd_shell_command;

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
} yamd_shell;

typedef struct yamd_shell_frame {
    const yamd_doc *doc;
    const char *title;      /* the window title: the file's base name */
} yamd_shell_frame;

void yamd_shell_init(yamd_shell *shell);
void yamd_shell_free(yamd_shell *shell);

/* The faces the reading view draws with. Borrowed; NULL draws no glyphs. */
void yamd_shell_set_fonts(yamd_shell *shell, const struct yamd_font_chain *fonts);

/* Builds one frame. Returns the command the user asked for this frame, or
 * YAMD_CMD_NONE. */
yamd_shell_command yamd_shell_build(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame);

#endif /* YAMD_SHELL_SHELL_H */
