/* The window's frame: menu bar, tab strip, editing canvas and status bar
 * (docs/03 §3.2, §3.3). Every region here is a CUI component; what YaMD owns
 * is the content and the commands behind them.
 */
#ifndef YAMD_SHELL_SHELL_H
#define YAMD_SHELL_SHELL_H

#include "core/caret_set.h"
#include "core/cmd.h"
#include "core/diagram_board.h"
#include "core/doc.h"
#include "service/fileops.h"
#include "service/io.h"
#include "service/keymap.h"
#include "service/settings.h"
#include "shell/doc_view.h"
#include "shell/enlarge_annotate.h"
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

/* Operations requested by the table hover toolbar and drag reordering
 * (FR-TBL-003/006, docs/03 §3.9.3). The shell reports the table's start offset
 * and the target row/column; the app carries the edit out after the frame. */
typedef enum yamd_table_op {
    YAMD_TABLE_OP_NONE = 0,
    YAMD_TABLE_OP_ALIGN_LEFT,
    YAMD_TABLE_OP_ALIGN_CENTER,
    YAMD_TABLE_OP_ALIGN_RIGHT,
    YAMD_TABLE_OP_ADD_ROW,
    YAMD_TABLE_OP_DELETE_ROW,
    YAMD_TABLE_OP_ADD_COL,
    YAMD_TABLE_OP_DELETE_COL,
    YAMD_TABLE_OP_DELETE_TABLE,
    YAMD_TABLE_OP_MOVE_ROW,
    YAMD_TABLE_OP_MOVE_COL
} yamd_table_op;

/* What the user asked for in the Image Operations panel (FR-IMG-006/007/008,
 * docs/03 §3.7): the panel hands the request and the field values to the app
 * after the frame; the app edits the document or settings and reports through
 * the status bar. */
typedef enum yamd_image_op {
    YAMD_IMAGE_OP_NONE = 0,
    YAMD_IMAGE_OP_INSERT,
    YAMD_IMAGE_OP_SET_RULE,
    YAMD_IMAGE_OP_SET_ROOT,
    YAMD_IMAGE_OP_UPLOAD_ALL,
    YAMD_IMAGE_OP_COPY_ALL,
    YAMD_IMAGE_OP_MOVE_ALL,
    YAMD_IMAGE_OP_OPEN_UPLOAD_SETTINGS,
    YAMD_IMAGE_OP_SAVE_UPLOAD,
    YAMD_IMAGE_OP_TEST_UPLOAD
} yamd_image_op;

/* Pages of the Preferences dialog (FR-PREF-001, docs/04 §4.11.2): the eight
 * sections in configuration-file order, followed by the Shortcuts page
 * (docs/03 §3.8.4, FR-CMD-002). */
typedef enum yamd_pref_page {
    YAMD_PREF_PAGE_GENERAL = 0,
    YAMD_PREF_PAGE_APPEARANCE,
    YAMD_PREF_PAGE_EDITOR,
    YAMD_PREF_PAGE_MARKDOWN,
    YAMD_PREF_PAGE_FILES,
    YAMD_PREF_PAGE_IMAGE,
    YAMD_PREF_PAGE_EXPORT,
    YAMD_PREF_PAGE_SPELLING,
    YAMD_PREF_PAGE_SHORTCUTS,
    YAMD_PREF_PAGE_COUNT
} yamd_pref_page;

/* What the user chose in the close-unsaved dialog (docs/03 §3.9.12): a tab
 * with unsaved changes asks whether to save before closing. */
/* Help > Check for Updates... (FR-SYS-005): the dialog's view of the app's
 * update job. The app owns the job and writes these fields before a frame;
 * the dialog only renders them and raises the pending flags the app drains
 * after the frame. */
typedef enum yamd_update_ui_state {
    YAMD_UPDATE_UI_CHECKING = 0, /* querying the release feed */
    YAMD_UPDATE_UI_UP_TO_DATE,   /* the running version is the latest */
    YAMD_UPDATE_UI_AVAILABLE,    /* a newer release is published */
    YAMD_UPDATE_UI_DOWNLOADING,  /* fetching and verifying the installer */
    YAMD_UPDATE_UI_READY,        /* verified installer on disk; restart applies it */
    YAMD_UPDATE_UI_ERROR         /* the check, download or install could not run */
} yamd_update_ui_state;

typedef enum yamd_close_choice {
    YAMD_CLOSE_NONE = 0,
    YAMD_CLOSE_SAVE,
    YAMD_CLOSE_DISCARD,
    YAMD_CLOSE_CANCEL
} yamd_close_choice;

/* Find bar button / key requests drained by the app after the frame
 * (docs/03 §3.9.8). */
typedef enum yamd_find_action {
    YAMD_FIND_ACT_NONE = 0,
    YAMD_FIND_ACT_NEXT,
    YAMD_FIND_ACT_PREV,
    YAMD_FIND_ACT_REPLACE_ONE,
    YAMD_FIND_ACT_REPLACE_ALL
} yamd_find_action;

#define YAMD_SHELL_MAX_TABS 64

/* Sidebar state (docs/03 §3.4.1, FR-FILE-011): the panels the sidebar shows,
 * whether it is visible, and its width as a fraction of the window. The app
 * owns the state (it is session state); the shell renders it. */
typedef enum yamd_sidebar_panel {
    YAMD_SIDEBAR_OUTLINE = 0,
    YAMD_SIDEBAR_FILES = 1,
    YAMD_SIDEBAR_TREE = 2,
    YAMD_SIDEBAR_SEARCH = 3,
    YAMD_SIDEBAR_BACKLINKS = 4
} yamd_sidebar_panel;

typedef struct yamd_sidebar_state {
    int visible;
    float ratio;   /* width as a fraction of the window width, 0..1 */
    int panel;     /* yamd_sidebar_panel */
    int outline_flat; /* outline panel: flat list instead of the collapsible tree */
} yamd_sidebar_state;

/* What one frame tells the sidebar builder. `ratio` is borrowed: CUI's split
 * divider writes through it while dragged, so the app's saved width follows
 * the gesture without a separate request. */
typedef struct yamd_shell_sidebar {
    int visible;
    int panel;
    float *ratio;
} yamd_shell_sidebar;

/* One entry of the document tab strip. The title is passed to CUI whole: the
 * app appends a "##tab<id>" key so two documents with the same base name keep
 * their own tab state while the caption shows only the name. */
typedef struct yamd_shell_tab {
    const char *title;
    int dirty;
} yamd_shell_tab;

struct yamd_workspace;
struct yamd_outline_cache;
struct yamd_search_panel;
struct yamd_quick_index;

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
    /* Caret blink: on for 0.53s after the last caret/document/scroll/click
     * activity, off for 0.53s, repeating while idle. Reset to visible on every
     * activity so typing or moving the caret never starts in the dark half. */
    double caret_blink_epoch;
    int caret_blink_on;
    int caret_blink_ready;
    int caret_blink_mode;
    const yamd_doc *caret_blink_doc;
    size_t caret_blink_caret;
    size_t caret_blink_anchor;
    size_t caret_blink_len;
    double caret_blink_scroll;
    int dark;
    /* Status bar visibility (Preferences > Appearance, FR-UI-006). On by
     * default; the app copies the setting before the first frame. */
    int show_status_bar;
    /* Whether the status bar was built in the last frame (test diagnostic). */
    int status_bar_built;
    int fullscreen;
    int always_on_top;
    int status_reading_wpm;
    char stats_label[128];
    char stats_lang_id[32];
    unsigned stats_serial;
    size_t stats_len, stats_caret, stats_anchor;
    int stats_wpm;
    double stats_next_due;
    int stats_dirty;
    unsigned stats_tab_id;            /* tab id the stats label/cache belongs to */
    size_t stats_cache_words, stats_cache_chars;
    int stats_cache_valid;
    /* FR-WYS-018: ':' emoji completion popup state. */
    int selection_toolbar_on;
    int toolbar_visible;
    int doc_remote_images;
    int toolbar_cmd;
    /* FR-MD-026: `[[` picker state, filled by app.c and drawn read-only here. */
    int wiki_open;
    int wiki_selected;
    int wiki_match_count;
    char wiki_query[65];
    size_t wiki_trigger_start;
    size_t wiki_query_start;
    int wiki_auto_closers;
    int wiki_match_indices[200];
    int wiki_chosen;        /* absolute match index clicked last frame, -1 none */
    int wiki_window_start;
    char wiki_label[12][256];
    char wiki_detail[12][256];
    int wiki_is_section[12];
    /* FR-CMD-006: slash-menu overlay state (app.c owns data, shell draws). */
    int slash_open;
    int slash_selected;
    int slash_match_count;
    int slash_match_indices[64];
    int slash_visible_count;
    int slash_commit_index; /* absolute match rank clicked last frame, -1 none */
    float slash_popup_x, slash_popup_y, slash_popup_w, slash_popup_h;
    int emoji_open;
    size_t emoji_start;
    int emoji_sel;
    int emoji_count;
    char emoji_names[8][48];
    char emoji_utf8[8][16];
    /* What the last frame laid out, for the tests and the report. */
    float canvas_x, canvas_y, canvas_w, canvas_h;
    uint32_t canvas_id;   /* CUI id of the editing canvas, for focus/IME checks */
    int frames_built;
    /* A new/opened/switched document asked for the keyboard: the next build
     * hands focus back to the canvas once no modal is in the way. */
    int canvas_focus_pending;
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
    /* FR-WYS-024 multi-caret Alt+drag gesture (plan D6): press point and the
     * live preview set painted while dragging. On release the preview is
     * cloned into `pending_cursors` for the app to apply after the frame
     * (`frame.doc` is const). `caret_limit_pending` asks the app to show the
     * cursor-limit message once. `frame_doc` is this frame's document, for the
     * rendered-view caret overlay. */
    int alt_drag_active;
    int alt_drag_started;
    size_t alt_drag_press_off;
    double alt_drag_press_x, alt_drag_press_y;
    double alt_drag_press_col;
    int alt_drag_press_line;
    int alt_drag_valid;
    yamd_caret_set alt_drag_preview;
    yamd_caret_set pending_cursors;
    int cursor_set_pending;
    int caret_limit_pending;
    const yamd_doc *frame_doc;
    /* Document vertical scrollbar drag state (canvas-local geometry is derived
     * from the view on each frame, never cached separately). */
    int scrollbar_drag;
    float scrollbar_grab;
    int scrollbar_prev_down;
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
    /* 1 on the frame when the command being returned came from the context
     * menu (so its handler uses context_offset rather than doc caret). */
    int context_pick_active;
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
    int close_prompt_for_window; /* 1: window-quit prompt, 0: single-tab close */
    yamd_close_choice close_choice;
    /* Sidebar state copied from the frame for the menu check marks and the
     * test seam, and a panel clicked in the nav strip for the app to apply after
     * the frame. The ratio pointer stays borrowed from the frame. */
    int sidebar_visible;
    int sidebar_panel;
    int sidebar_panel_request;
    int backlink_jump_request; /* 1-based item index; 0 = none */
    int backlink_refresh_request;
    int workspace_rescan_request; /* sort/filter toggles ask the app to rescan */
    float sidebar_ratio_fallback; /* used when the frame borrows no ratio */
    /* Sidebar panel state: the cached outline of the active document, the
     * search box/options/results, and the requests they hand to the app after
     * the frame (open a file from a tree/list/search result, jump to a heading
     * from the outline). */
    struct yamd_outline_cache *outline_cache;
    struct yamd_search_panel *search_panel;
    int outline_count;
    /* Outline presentation (FR-FILE-023): a flat list (no indentation, no
     * collapsing) or the default collapsible tree; collapsed flags per heading
     * index for the active tab; drag-reorder gesture state and the source move
     * request handed to the app after the frame. */
    int outline_flat;
    unsigned long long *outline_collapsed; /* keys of folded headings (stable across edits) */
    int outline_collapsed_count;
    int outline_collapsed_cap;
    unsigned outline_tab_id;
    int outline_visible;
    int outline_drag_press;
    int outline_drag_from;
    int outline_drag_active;
    float outline_drag_press_x;
    float outline_drag_press_y;
    int outline_move_pending;
    size_t outline_move_start;
    size_t outline_move_end;
    size_t outline_move_at;
    int outline_move_top_level;
    int search_files;
    int search_matches;
    int outline_jump_pending;
    size_t outline_jump_offset;
    int file_open_pending;
    char file_open_path[1024];
    size_t file_open_offset;
    int file_open_has_offset;
    /* Quick open (Ctrl+P, docs/03 §3.7): a modal with a query field and the
     * fuzzy-matched file list. The index is built when the dialog opens from
     * the open folder; the selected result is handed to the app through the
     * same file_open_pending fields as the sidebar. */
    struct yamd_quick_index *quick_index;
    bool quick_open_open;
    char quick_open_query[128];
    int quick_open_selected;
    int quick_open_match_count;
    int quick_open_focus;
    int quick_open_built;
    char quick_open_root[1024];
    /* Command palette modal (FR-CMD-003, docs/03 §3.9.15): ranked search over
     * every other command-table entry, dynamic shortcut labels, disabled rows
     * and dispatch. palette_results holds command ids in display order. */
    bool palette_open;
    char palette_query[256];
    int palette_selected;
    int palette_count;
    int palette_focus;
    int palette_results[YAMD_CMD_COUNT];
    /* In-document find / replace bar (docs/03 §3.9.8): floats at the canvas's
     * top-right corner, non-modal. Inputs set find_count_dirty / find_action;
     * the app recomputes matches and updates doc selection after the frame. */
    bool find_open;
    int find_replace_mode;      /* 0: query row only, 1: replace row shown */
    char find_query[256];
    char find_replacement[256];
    int find_case_sensitive;
    int find_whole_word;
    int find_regex;             /* query is a regular expression */
    int find_regex_error;       /* last regex compile failed (UI hint) */
    int find_focus_pending;     /* focus the query input next frame */
    int find_count_dirty;       /* query/options edited: recompute matches */
    int find_action;            /* yamd_find_action, one-shot request */
    struct yamd_text_span *find_matches;
    int find_match_count;
    int find_match_index;       /* 0-based current match, -1 when none */
    unsigned find_last_rev;     /* doc revision the match list came from */
    float find_bar_x, find_bar_y, find_bar_w, find_bar_h;
    /* Open and Save As dialogs (FR-FILE-001): CUI's file picker, one per
     * command. A chosen path is handed to the app as a pending request. */
    bool open_picker_open;
    char open_picker_start[1024];
    bool save_as_picker_open;
    char save_as_picker_start[1024];
    char save_as_picker_name[256];
    int save_as_pending;
    char save_as_path[1024];
    /* Synchronous confirm hooks for the Open / Save As pickers: when set, the
     * picker runs the action itself and keeps the dialog open with the returned
     * error text on failure. */
    bool (*save_as_confirm)(void *user, const char *path, char *err, size_t err_cap);
    void *save_as_confirm_user;
    bool (*open_confirm)(void *user, const char *path, char *err, size_t err_cap);
    void *open_confirm_user;
    /* Export dialog (FR-IO-002/008, docs/03 §3.9.11): formats on the left,
     * the selected format's options on the right. `export_work` is a working
     * copy of the saved last export, loaded when the dialog opens; Export
     * hands the working selections to the app (1), Export with last settings
     * asks for the saved ones (2). The app then opens the save picker. */
    bool export_dialog_open;
    yamd_export_options export_work;
    int export_request_pending;
    /* 1 when the picker was opened by Export in the dialog (remember the
     * result as the last export), 0 for Export with last settings. */
    int export_remember;
    /* 1 while the Export dialog was opened by File > Export visible range...
     * (NFR-PERF-039): the next job snapshot is the source range of the blocks
     * currently visible. Consumed by the job or cleared when the dialog closes
     * without requesting an export. */
    int export_visible;
    /* Active custom export menu (FR-IO-010): order, visibility and labels of
     * the Export menu items; copied from settings at startup and after a
     * Preferences save. */
    yamd_export_menu export_menu;
    /* Export save picker (FR-IO-002): CUI's save picker with an HTML filter;
     * the chosen path is handed to the app to write. */
    bool export_picker_open;
    char export_picker_start[1024];
    char export_picker_name[256];
    int export_pending;
    char export_path[1024];
    /* 1 while the export picker and pending request belong to the external
     * command export (FR-IO-007): the picker asks for the command's output
     * file and the app runs the configured template instead of a format. */
    int export_external;
    /* Background jobs on the shell's own worker queue: search and the
     * quick-open file index. `*_job` is the latest job context; older ones
     * are cancelled and dropped when their completion arrives. */
    struct yamd_task_queue *tasks;
    struct yamd_shell_job *search_job;
    struct yamd_shell_job *quick_job;
    int search_pending;
    int quick_pending;
    char quick_req_root[1024]; /* folder the quick-open index was last asked for */
    /* The outline rebuild runs on its own queue: it is triggered by every edit
     * while the outline panel is open and must not queue behind a long search
     * (or hold one up). One job at a time; the latest revision wins. */
    struct yamd_task_queue *outline_tasks;
    struct yamd_shell_job *outline_job;
    /* File tree operations (FR-FILE-012): the selected entry in the file
     * panels, the name prompt for New file / New folder / Rename, and the
     * operation request handed to the app after the frame. */
    char file_selected_path[1024];
    bool fs_prompt_open;
    int fs_prompt_kind;
    char fs_prompt_title[64];
    char fs_prompt_target[1024];
    char fs_prompt_value[256];
    int fs_prompt_focus;
    int fs_request_pending;
    int fs_request_kind;
    char fs_request_target[1024];
    char fs_request_name[256];
    /* Insert Table (FR-TBL-001, Ctrl+T): a modal asking for the row and column
     * counts; confirming hands the sizes to the app, which inserts the table's
     * source at the caret after the frame. */
    bool table_dialog_open;
    int table_dialog_focus;
    double table_rows;
    double table_cols;
    int table_insert_pending;
    int table_pending_rows;
    int table_pending_cols;
    /* Dragging a table column boundary (FR-TBL-005): the press must land
     * within a few points of the boundary, then the pointer's horizontal
     * travel is turned into a delimiter dash count change on release. */
    int table_resize_active;
    size_t table_resize_start;
    int table_resize_col;
    double table_resize_x0;
    double table_resize_x;
    double table_resize_width;
    int table_resize_pending;
    size_t table_resize_pending_start;
    int table_resize_pending_col;
    double table_resize_pending_dx;
    double table_resize_pending_width;
    /* Table hover state (FR-TBL-003): the table under the pointer and the cell
     * in it, the table's window rectangle, and the toolbar built above it. */
    int table_hover_valid;
    int table_hover_block;
    size_t table_hover_start;
    int table_hover_row;
    int table_hover_col;
    double table_hover_x, table_hover_y, table_hover_w, table_hover_h;
    /* The viewport the hover rectangle was measured in. The bridge box below
     * is kept in window coordinates, so it only describes the table while the
     * scroll offset, document and canvas rectangle still match; once the view
     * scrolls the table moves under a stationary pointer and the hover has to
     * be hit-tested afresh instead of held at its old screen position. */
    double table_hover_scroll;
    const yamd_doc *table_hover_doc;
    float table_hover_canvas_x, table_hover_canvas_y;
    float table_hover_canvas_w, table_hover_canvas_h;
    /* One frame after an edit the parse knows the table block while the lazy
     * index is still to be rebuilt by the next paint; the cards keep their
     * measured rectangles for that frame instead of collapsing or moving. */
    int table_hover_pending;
    int table_toolbar_shown;
    double table_toolbar_x, table_toolbar_y, table_toolbar_w, table_toolbar_h;
    /* Row/column head buttons (FR-TBL-004): compact add/delete pairs beside
     * the hovered body row and above the hovered column, plus their window
     * rectangles so the pointer can move onto them without losing the table
     * hover state. */
    int table_row_head_shown;
    double table_row_head_x, table_row_head_y, table_row_head_w, table_row_head_h;
    int table_column_head_shown;
    double table_column_head_x, table_column_head_y, table_column_head_w, table_column_head_h;
    /* Over-limit insertion dialog (FR-TBL-004): adding rows to a table that
     * already has 10 rows, or columns to one with 6 columns, asks how many to
     * add instead of adding one. The shell collects the count; the app applies
     * it after the frame. */
    bool table_count_dialog_open;
    int table_count_focus;
    int table_count_kind; /* 0 rows, 1 columns */
    double table_count_value;
    size_t table_count_start;
    int table_count_row, table_count_col;
    int table_count_pending;
    int table_count_pending_kind;
    int table_count_pending_count;
    size_t table_count_pending_start;
    int table_count_pending_row, table_count_pending_col;
    /* Table drag reordering (FR-TBL-006): pressing in a body row's left
     * padding strip arms a row drag; the header row's top strip arms a column
     * drag. Past the threshold the target row/column follows the pointer and
     * releasing hands the move to the app. */
    int table_drag_armed; /* 0 none, 1 row, 2 column */
    int table_drag_active;
    int table_drag_block;
    int table_drag_from_row, table_drag_from_col;
    int table_drag_target_row, table_drag_target_col;
    size_t table_drag_start;
    double table_drag_x0, table_drag_y0;
    /* Image insertion (FR-IMG-001): the modal file picker and dropped-file
     * request hand a path to the app after the frame. */
    bool image_picker_open;
    char image_picker_start[1024];
    int image_insert_pending;
    char image_insert_path[1024];
    int image_drop_pending;
    char image_drop_path[1024];
    /* Upload command confirmation (NFR-SEC-003): shows the complete command
     * line before the first run; `upload_confirm_result` is 1 on accept, -1 on
     * cancel, drained by the app after the frame. */
    bool upload_confirm_open;
    char upload_confirm_text[2048];
    int upload_confirm_result;
    /* External command confirmation (FR-IO-007, NFR-SEC-003): shows the
     * complete formatted command line before the first run of a configured
     * command; `external_confirm_result` is 1 on accept, -1 on cancel. */
    bool external_confirm_open;
    char external_confirm_text[4096];
    int external_confirm_result;
    /* Ctrl+Click links (FR-MD-007): the clicked target goes to the app, which
     * resolves it. External URLs and missing local files stop here for a
     * confirm dialog (`link_confirm_kind` 1 external, 2 create); accepted
     * requests reach the app through link_open_pending / link_create_pending. */
    int link_click_pending;
    char link_click_target[2048];
    bool link_confirm_open;
    int link_confirm_kind;
    char link_confirm_url[2048];
    char link_confirm_path[1024];
    int link_open_pending;
    char link_open_target[2048];
    int link_create_pending;
    char link_create_path[1024];
    /* Spelling context menu (FR-FIND-005): a right click on an underlined
     * word remembers it so the popup can offer suggestions and "Learn word";
     * the chosen action travels to the app as a pending request. */
    int spell_menu_hit;
    char spell_menu_word[128];
    size_t spell_menu_start;
    size_t spell_menu_end;
    int spell_replace_pending;
    char spell_replace_word[128];
    char spell_replace_with[128];
    size_t spell_replace_start;
    size_t spell_replace_end;
    int spell_learn_pending;
    char spell_learn_word[128];
    /* Image selection and corner resize (FR-005): clicking a rendered picture
     * selects it and draws handles; pressing a corner and dragging produces a
     * new pixel size, handed to the app after the release frame. */
    int image_selected;
    size_t image_sel_start, image_sel_end;
    int image_resize_active;
    int image_resize_corner; /* bit 0: right, bit 1: bottom */
    size_t image_resize_start, image_resize_end;
    double image_resize_x0, image_resize_y0;
    double image_resize_w0, image_resize_h0;
    int image_resize_pending;
    size_t image_resize_pending_start, image_resize_pending_end;
    int image_resize_pending_w, image_resize_pending_h;
    /* Image operations panel (FR-IMG-006/007/008, docs/03 §3.7): the modal
     * dialog, its working fields, the folder picker for "move or copy all",
     * and the request the app drains after the frame. */
    bool image_ops_open;
    int image_ops_rule;          /* 0 keep, 1 copy, 2 upload */
    char image_ops_root[1024];
    char image_ops_folder[1024];
    bool image_ops_folder_picker_open;
    char image_ops_folder_start[1024];
    int image_op_pending;
    yamd_image_op image_op;
    int image_op_rule;
    char image_op_root[1024];
    char image_op_folder[1024];
    int image_op_preset;
    char image_op_command[1024];
    /* Upload tool settings dialog (FR-IMG-008): preset select, command input
     * and Test upload. The panel opens it through YAMD_IMAGE_OP_OPEN_UPLOAD_SETTINGS;
     * Save/Test capture the working preset and command for the app. */
    bool upload_settings_open;
    int upload_settings_preset;
    char upload_settings_command[1024];
    /* Code block hover controls (FR-CODE-001/005, docs/03 §3.9.5): the
     * top-level fenced code block showing them, whether the language field is
     * expanded (caret inside) or collapsed to a label (hover only), its
     * working buffer, and the requests the app drains after the frame. */
    int code_ui_visible;
    int code_ui_block;
    int code_ui_editing;
    int code_ui_readonly;
    char code_ui_lang[128];
    int code_lang_pending;
    int code_lang_pending_block;
    char code_lang_pending_value[128];
    int code_copy_pending;
    int code_focus_pending;
    size_t code_focus_offset;
    int code_lang_focus_pending;
    int code_ctrl_shown;
    int code_ctrl_block;
    double code_ctrl_x, code_ctrl_y, code_ctrl_w, code_ctrl_h;
    /* Last known geometry of the block showing the controls: reused for the
     * frame after an edit invalidates the view's height index, so the controls
     * (and the focused language field) do not blink out for one frame. */
    double code_block_left, code_block_top, code_block_height, code_block_width;
    /* Time of the last Copy click, so the header's copy glyph can turn into a
     * check mark briefly (CUI's copy button feedback). */
    double code_copy_at;
    /* Language completion shown under the focused language field (FR-CODE-001):
     * prefix matches from the known language names, clicked to apply. */
    int code_suggest_shown;
    int code_suggest_count;
    double code_suggest_x, code_suggest_y, code_suggest_w, code_suggest_h;
    /* After a completion is clicked the list stays closed until the language
     * field is focused again (otherwise picking "python" would immediately
     * suggest its longer alias "python3"). */
    int code_suggest_suppress;
    int code_suggest_had_kb;
    /* Preferences dialog (File > Preferences..., Ctrl+,): the Image page's
     * working fields, copied from yamd_settings on open and applied by the
     * app after the frame when Save is pressed. */
    bool preferences_open;
    int preferences_page;
    bool preferences_remote_images;
    int preferences_rule;
    char preferences_folder[1024];
    char preferences_export_dir[1024];
    char preferences_export_command[1024];
    /* Working copy of the custom export menu edited on the Export page
     * (FR-IO-010); Save cleans the labels and persists it to config.jsonc. */
    yamd_export_menu preferences_export_menu;
    bool preferences_relative;
    bool preferences_dot_prefix;
    int preferences_upload_preset;
    char preferences_upload_command[1024];
    int preferences_save_pending;
    int preferences_save_page; /* page shown when Save was pressed */
    int preferences_refocus;
    /* Preferences page body: the page content scrolls in a viewport capped by
     * the dialog's height budget; it shrinks to the measured content height
     * when a page is shorter. The measurement is per page. */
    int preferences_body_page;
    /* Image page scope (FR-IMG-002): global defaults or this document's
     * front-matter overrides. Each scope keeps its own working copy of the
     * four document-capable fields while the dialog is open. */
    int preferences_scope; /* 0 global, 1 this document */
    int preferences_clear_pending;
    int preferences_global_rule;
    char preferences_global_folder[1024];
    bool preferences_global_relative;
    bool preferences_global_dot_prefix;
    int preferences_doc_rule;
    char preferences_doc_folder[1024];
    bool preferences_doc_relative;
    bool preferences_doc_dot_prefix;
    /* Working fields of the other Preferences pages: General, Appearance,
     * Editor, Markdown and Files. Copied from yamd_settings when the dialog
     * opens and applied by the app after Save. */
    bool preferences_restore_session;
    bool preferences_auto_update;
    /* General page: interface language id working copy (FR-PREF-003). */
    char preferences_language[32];
    bool preferences_dark;
    double preferences_font_size;
    double preferences_content_width;
    char preferences_font_family[YAMD_FONT_FAMILY_MAX];
    bool preferences_show_status_bar;
    char preferences_light_theme[64];
    char preferences_dark_theme[64];
    /* Appearance custom-theme filename input expanded (light/dark). */
    bool preferences_theme_custom_ui[2];
    int preferences_default_eol;
    bool preferences_auto_pair_brackets;
    bool preferences_auto_pair_markdown;
    bool preferences_smart_quotes;
    bool preferences_smart_dashes;
    bool preferences_code_highlight;
    bool preferences_markdown_strict;
    bool preferences_code_line_numbers;
    bool preferences_code_wrap;
    char preferences_code_default_language[64];
    double preferences_autosave_interval;
    bool preferences_spell_check;
    char preferences_spell_dictionary[1024];
    bool spell_picker_open;
    char spell_picker_start[1024];
    /* Key bindings (FR-CMD-002, docs/03 §3.8.4): the live map the window
     * dispatches against, and the Shortcuts page's working copy copied on
     * open; Save hands the working copy to the app, Close/Esc discards it.
     * `cmd_shortcut_label` keeps the formatted label of each command's active
     * binding for the menu items (static storage for the frame). */
    yamd_keymap keymap;
    yamd_keymap preferences_keymap;
    char cmd_shortcut_label[YAMD_CMD_COUNT][40];
    unsigned char cmd_shortcut_show[YAMD_CMD_COUNT];
    /* Shortcuts page: how many rows currently show a conflict note (exposed
     * for tests; 2 for a conflicting pair, 0 when none). */
    int preferences_conflicts;
    /* Result of the last Test upload (FR-IMG-008): shown in its own modal
     * ("Test Upload Result") with the returned address or the error text;
     * cancelled tests do not open it. */
    bool upload_result_open;
    int upload_result_ok;
    char upload_result_text[2048];
    /* Help > About YaMD: the modal with the app mark (embedded from images/),
     * version and CUI version. The mark is a picture in the context the
     * dialog was last drawn in, rebuilt when the theme changes. */
    bool about_open;
    yamd_ui_image about_logo;
    yamd_ui *about_logo_ui;
    int about_logo_dark; /* theme of the cached mark: 0 light, 1 dark, -1 none */
    /* Interactive CUI board viewer for a flowchart (plan A): the persistent
     * board model (cards keep their positions while dragged) and view state. */
    bool diagram_board_open;
    bool diagram_board_allow_move;
    int diagram_board_fit_request;
    float diagram_board_view[3];
    unsigned long long diagram_board_reset_btn_id;
    yamd_diag_board_model diagram_board;
    /* Explicit source offset set by a per-diagram preview button press,
     * consumed once by YAMD_CMD_DIAGRAM_BOARD (never falls back to the first
     * flowchart). Last frame's overlay button rects (window coords) are kept
     * for geometry assertions in tests. */
    size_t diagram_board_target_offset;
    int diagram_board_target_valid;
    int diagram_board_btn_count;
    float diagram_board_btn_rects[16][4];
    /* Enlarge preview modal (image / table / code / diagram): shows the item's
     * original-resolution or 2x supersampled render in a zoomable viewer.
     * Geometry and state live on the shell so modal flags and cleanup match
     * the other shell dialogs. */
    bool enlarge_open;
    int enlarge_kind; /* YAMD_ENLARGE_* */
    int enlarge_block;
    size_t enlarge_src_start, enlarge_src_end;
    int enlarge_dirty;
    yamd_ui_image enlarge_tex;
    yamd_ui *enlarge_tex_ui;
    int enlarge_tex_w, enlarge_tex_h; /* texture pixel dimensions */
    int enlarge_img_w, enlarge_img_h; /* logical viewer dimensions */
    float enlarge_zoom, enlarge_cx, enlarge_cy;
    int enlarge_img_btn_shown;
    float enlarge_img_btn_rect[4];
    size_t enlarge_img_src_start, enlarge_img_src_end;
    int enlarge_tbl_btn_shown;
    float enlarge_tbl_btn_rect[4];
    int enlarge_code_btn_shown;
    float enlarge_code_btn_rect[4];
    int enlarge_diag_btn_count;
    float enlarge_diag_btn_rects[16][4];
    /* Help > Check for Updates...: the modal, its state (yamd_update_ui_state),
     * the newest version and release notes, the status or error sentence, the
     * download progress (0..1, negative while unknown) and whether a verified
     * installer can be downloaded. The pending flags carry a button press to
     * the app, which clears them after the frame. */
    bool update_open;
    int update_state;
    char update_version[64];
    char update_notes[1024];
    char update_message[512];
    double update_progress;
    int update_can_download;
    int update_download_pending;
    int update_cancel_pending;
    int update_apply_pending;
    int update_retry_pending;
    /* Background upload status bar "Cancel" was clicked; the app drains it. */
    int upload_cancel_request;
    /* Background export status bar "Cancel export" was clicked; the app
     * drains it. */
    int export_cancel_request;
    /* A toolbar or drag-reorder operation handed to the app after the frame. */
    int table_op_pending;
    yamd_table_op table_op;
    size_t table_op_start;
    int table_op_row, table_op_col;
    int table_op_a, table_op_b;
    /* Format the Export dialog's options scroll pane was last laid out for:
     * changing it scrolls the pane back to the top (-1 forces a reset whenever
     * the dialog opens). Kept at the end so appending never moves earlier
     * fields. */
    int export_body_format;
    /* Overflow popup (`…`) rectangle while open (and a brief close hold so an
     * item chosen from the menu still fires on the next frame): keeps the hover
     * bridge over the menu instead of dropping the table under the pointer. */
    int table_toolbar_overflow_open, table_toolbar_overflow_hold;
    double table_toolbar_overflow_x, table_toolbar_overflow_y, table_toolbar_overflow_w, table_toolbar_overflow_h;
    /* Enlarged viewer annotations & presentation (方案 B in-memory cache).
     * Appended at the end; `enlarge_an` borrows a heap-stable cache doc. */
    yamd_an_cache enlarge_an_cache;
    yamd_an_doc *enlarge_an;
    yamd_an_overlay enlarge_an_overlay;
    int enlarge_tool;
    cui_color enlarge_color; /* current annotation color (default #EF4444, alpha 255) */
    cui_id enlarge_color_picker_id; /* resolved CUI color picker trigger id in toolbar scope */
    int enlarge_width_idx; /* 0 thin (2), 1 medium (3.5), 2 thick (6); default 1 */
    uint64_t enlarge_selected_id;
    uint64_t enlarge_erase_hover_id;
    float *enlarge_draft_pts;
    int enlarge_draft_cap, enlarge_draft_n;
    bool enlarge_drafting;
    float enlarge_shape_x0, enlarge_shape_y0, enlarge_shape_x1, enlarge_shape_y1;
    uint64_t enlarge_move_id;
    float enlarge_move_last_lx, enlarge_move_last_ly;
    float enlarge_move_total_dx, enlarge_move_total_dy;
    bool enlarge_moving_item, enlarge_erasing, enlarge_manual_pan;
    float enlarge_pan_prev_x, enlarge_pan_prev_y;
    bool enlarge_text_editing, enlarge_text_input_focused, enlarge_text_focus_request;
    char enlarge_text_buf[2048];
    float enlarge_text_lx, enlarge_text_ly;
    float enlarge_text_box_screen[4];
    bool enlarge_space_down;
    bool enlarge_esc_pending, enlarge_text_submit_pending;
    int enlarge_tool_key_pending; /* -1 none, else yamd_an_tool */
    int enlarge_zoom_key_pending; /* 0 none, 1 in, -1 out, 2 fit, 3 actual 100% */
    bool enlarge_undo_pending, enlarge_redo_pending, enlarge_delete_pending, enlarge_fs_key_pending;
    bool enlarge_mdown_prev[3];
    bool enlarge_hook_installed;
    bool enlarge_os_fs_owned;
    bool enlarge_present;
    bool enlarge_present_req, enlarge_present_target, enlarge_pre_frame_active;
    int enlarge_view_snap_frames; /* frames left for immediate viewer fit/pos landing after mode switch */
    bool enlarge_doc_hold; /* skip document repaint under the opaque presentation/transition surface */
    int enlarge_sw_present; /* 1 while frame presentation is routed through CUI software rasterizer */
    int enlarge_fs_phase; /* 0 idle; 1 warming target-size frame offstage; 2 exit applied under the cover; 3 enter applied under the cover */
    bool enlarge_fs_target_on; /* destination of the transition in progress */
    int enlarge_fs_w, enlarge_fs_h; /* offstage target size in pixels */
    int enlarge_windowed_pw, enlarge_windowed_ph; /* client pixels recorded before presentation fullscreen */
    double enlarge_sw_restore_at; /* legacy fallback (no offstage): cui_time deadline to restore GL */
    int enlarge_present_toolbar_idle;
    bool enlarge_color_pop, enlarge_width_pop, enlarge_color_close_pending;
    float enlarge_color_pop_rect[4];
    yamd_ui *enlarge_ui_ptr; /* borrowed; always checked with yamd_ui_is_registered */
    char enlarge_doc_key[1024];
    unsigned char *enlarge_base_rgba; /* CPU copy of texture pixels for PNG export */
    int enlarge_base_w, enlarge_base_h;
    bool enlarge_png_picker_open;
    char enlarge_export_path[1024];
    int enlarge_export_pending;
    char enlarge_export_msg[256];
    int enlarge_export_msg_frames;
    float enlarge_toolbar_rect[4];
    char enlarge_png_dir[1024];
    char enlarge_png_name[256];
    int enlarge_pan_button; /* CUI_MOUSE_LEFT or CUI_MOUSE_MIDDLE */
} yamd_shell;

struct yamd_backlink_item;
typedef struct yamd_backlinks_view {
    const char *doc_label;
    int loading;
    const struct yamd_backlink_item *items;
    int count;
    int total_count;
} yamd_backlinks_view;

typedef struct yamd_shell_frame {
    const yamd_doc *doc;
    const char *title;      /* the window title: the file's base name */
    const char *status;     /* last action notice shown in the status bar, or NULL */
    const yamd_shell_tab *tabs; /* the open documents, or NULL for one implicit tab */
    int tab_count;
    int active_tab;
    const yamd_shell_sidebar *sidebar; /* NULL: no sidebar this frame */
    const yamd_backlinks_view *backlinks;
    struct yamd_workspace *workspace; /* open folder for the file panels */
    unsigned active_tab_id;           /* stable id of the active tab, for caches */
    /* Background upload shown in the status bar where the saved state sits
     * (FR-IMG-008, docs/03 §3.4.3): active while a job runs, with its item
     * progress, and a clickable Cancel item. */
    int upload_active;
    int upload_done;
    int upload_total;
    /* Background export (FR-IO-002, docs/03 §3.9.11): active while a job
     * runs, its progress 0..100 and the target file's base name for the
     * status bar, with a clickable Cancel export item. */
    int export_active;
    int export_progress;
    const char *export_name;
} yamd_shell_frame;

/* FR-WYS-024 (plan D6): per-line resolver used by yamd_mc_drag_carets. It
 * maps a 1-based source line and a drag position `target` (canvas-local x in
 * the rendered view, 1-based column in the source view) to a byte offset in
 * `doc`. Returns 0 with *out_offset filled, non-zero when the line cannot be
 * measured. */
typedef int (*yamd_mc_col_resolver)(void *user, int line_1based, double target, size_t *out);

/* FR-WYS-024 pure Alt+drag mapping: for every source line from line_a to
 * line_b inclusive, builds the cursor (anchor = resolve(line, ta),
 * caret = resolve(line, tb)); equal offsets give a point cursor. line_b (the
 * drag's moving end) is the primary cursor and sits at items[0] after
 * normalisation. Out-of-range lines, a span beyond YAMD_MULTI_CARET_MAX, a
 * resolver failure on any line or allocation failure make it return 0 with
 * `out` empty (never a partial set). On success returns 1; the caller's
 * initialised `out` is owned by the caller and freed with yamd_caret_set_free. */
int yamd_mc_drag_carets(const yamd_doc *doc, int line_a, int line_b, double ta, double tb,
                        yamd_mc_col_resolver resolve, void *user, yamd_caret_set *out);

/* Non-zero while any modal dialog is open (its close dialog, pickers,
 * Preferences, About, Check for Updates...). */
int yamd_shell_modal_open(const yamd_shell *shell);

void yamd_shell_init(yamd_shell *shell);
void yamd_shell_free(yamd_shell *shell);

/* Enlarge preview modal kinds. */
enum {
    YAMD_ENLARGE_IMAGE = 1,
    YAMD_ENLARGE_TABLE = 2,
    YAMD_ENLARGE_CODE = 3,
    YAMD_ENLARGE_DIAGRAM = 4
};
/* Opens the enlarge preview modal for an element (texture is built lazily on
 * the next dialog frame). `block_index` is the lazy view block index for table,
 * code and diagram; [src_start, src_end) identifies the image for IMAGE. */
void yamd_shell_enlarge_open(yamd_shell *shell, int kind, int block_index,
                             size_t src_start, size_t src_end);
void yamd_shell_enlarge_close(yamd_shell *shell);
/* Runs before CUI reads window metrics (cui_app pre_frame hook): applies any
 * requested presentation mode switch atomically with OS fullscreen. */
void yamd_shell_enlarge_pre_frame(yamd_shell *shell, yamd_ui *ui);

/* Queues a presentation mode switch; applied at pre_frame (or next dialog build
 * in headless contexts), never mid-frame with mismatched viewport metrics. */
void yamd_shell_enlarge_set_present(yamd_shell *shell, int on);
/* Resolves the element at document source offset `offset` (image, table,
 * code block or diagram preview) and opens its enlarge preview. Returns 1. */
int yamd_shell_enlarge_open_at(yamd_shell *shell, size_t offset);
/* Switch active annotation tool (cancels an in-progress draft/batch). */
void yamd_shell_enlarge_set_tool(yamd_shell *shell, int tool);
/* Export current base image + vector annotations as a 2x PNG file. Returns 1
 * on success, 0 on failure; never writes the Markdown source. */
int yamd_shell_enlarge_export_png(yamd_shell *shell, const char *path, char *err, size_t err_cap);

/* Waits until background search and quick-open jobs have finished (their
 * results are applied by the next frame's poll; used by tests and app flush). */
void yamd_shell_wait_idle(yamd_shell *shell);

/* The faces the reading view draws with. Borrowed; NULL draws no glyphs. */
void yamd_shell_set_fonts(yamd_shell *shell, const struct yamd_font_chain *fonts);

/* Builds one frame. Returns the command the user asked for this frame, or
 * YAMD_CMD_NONE. */
yamd_shell_command yamd_shell_build(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame);

/* Installs a keymap as the live accelerators of the window (startup load and
 * Preferences Save) and refreshes the menu shortcut labels. */
void yamd_shell_set_keymap(yamd_shell *shell, const yamd_keymap *keymap);
/* Installs the custom export menu (FR-IO-010); NULL or invalid values fall
 * back to the built-in order and visibility. */
void yamd_shell_set_export_menu(yamd_shell *shell, const yamd_export_menu *menu);

/* The live keymap (tests and the app read the current bindings). */
const yamd_keymap *yamd_shell_keymap(const yamd_shell *shell);

/* Is the command enabled for the given document in this window? The menu
 * items derive their disabled state from the same rule; tests and the command
 * layer use this for read-only checks (FR-WYS-019). */
int yamd_shell_command_enabled(const yamd_shell *shell, const yamd_ui *ui,
                               const yamd_doc *doc, yamd_command cmd);

/* Command-palette availability and shortcut label (FR-CMD-005). Entry version
 * also accepts a stack-built catalog row (for AVAIL_LATER tests); command
 * version resolves the command through yamd_cmd_find. Palette availability
 * matches the menus except that AVAIL_EXPORT_ITEM does not require the format
 * to be checked into the custom export menu. */
int yamd_shell_palette_entry_enabled(const yamd_shell *shell, const yamd_ui *ui,
                                     const yamd_doc *doc, const yamd_cmd_entry *entry);
int yamd_shell_palette_command_enabled(const yamd_shell *shell, const yamd_ui *ui,
                                       const yamd_doc *doc, yamd_command cmd);
/* Formats the active binding for the palette row in the current frame. Returns
 * 1 and fills `out` when the command has a visible shortcut, 0 when unbound. */
int yamd_shell_palette_shortcut_text(const yamd_shell *shell, yamd_command cmd,
                                     char *out, size_t cap);

#endif /* YAMD_SHELL_SHELL_H */
