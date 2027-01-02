/* The command table (docs/04 §4.6): one row per user-triggerable action, and
 * the single source the menu bar and the context menu are generated from.
 *
 * The M4 slice holds the commands the editor can already carry out. A row
 * names the command's id, its menu label, the shortcut label printed beside
 * it, the menu it belongs to (and the group inside that menu - a change of
 * group is a separator), the context kinds whose right-click menu shows it,
 * how its enabled state and check mark are decided, and which milestone
 * later will bring it. Commands that belong to a later milestone are still
 * listed so they stay greyed out in their documented place rather than
 * disappearing and reappearing.
 *
 * The table is data only: the shell decides enabled/checked state and draws
 * the items; the app carries out the chosen id. That split is what lets the
 * menu traversal case drive every item through the real menu and compare it
 * with calling the command directly.
 */
#ifndef YAMD_CORE_CMD_H
#define YAMD_CORE_CMD_H

#include <stddef.h>

typedef enum yamd_command {
    YAMD_CMD_NONE = 0,
    YAMD_CMD_NEW,
    YAMD_CMD_NEW_WINDOW,
    YAMD_CMD_NEW_TAB,
    YAMD_CMD_OPEN,
    YAMD_CMD_QUICK_OPEN,
    YAMD_CMD_SAVE,
    YAMD_CMD_SAVE_AS,
    YAMD_CMD_EXPORT,
    /* File > Export visible range...: exports only the top-level blocks
     * currently visible in the reading view (NFR-PERF-039). */
    YAMD_CMD_EXPORT_VISIBLE,
    /* FR-IO-010: repeat the last successful export, and one export item per
     * format in the customisable Export menu (contiguous, in the format
     * enum's order). */
    YAMD_CMD_EXPORT_LAST,
    YAMD_CMD_EXPORT_HTML,
    YAMD_CMD_EXPORT_PDF,
    YAMD_CMD_EXPORT_IMAGE,
    YAMD_CMD_EXPORT_DOCX,
    YAMD_CMD_EXPORT_ODT,
    YAMD_CMD_EXPORT_RTF,
    YAMD_CMD_EXPORT_EPUB,
    YAMD_CMD_EXPORT_LATEX,
    YAMD_CMD_EXPORT_MEDIAWIKI,
    YAMD_CMD_REOPEN_CLOSED,
    YAMD_CMD_EXIT,
    YAMD_CMD_UNDO,
    YAMD_CMD_REDO,
    YAMD_CMD_CUT,
    YAMD_CMD_COPY,
    YAMD_CMD_PASTE,
    YAMD_CMD_FIND,
    /* In-document find bar navigation and replace (docs/03 §3.9.8). */
    YAMD_CMD_REPLACE,
    YAMD_CMD_FIND_NEXT,
    YAMD_CMD_FIND_PREV,
    YAMD_CMD_SOURCE_MODE,
    /* Reading / writing view modes (FR-WYS-004, FR-WYS-005). */
    YAMD_CMD_FOCUS_MODE,
    YAMD_CMD_TYPEWRITER_MODE,
    YAMD_CMD_TYPEWRITER_STRICT,
    YAMD_CMD_READ_ONLY,
    YAMD_CMD_SIDEBAR_TOGGLE,
    YAMD_CMD_SIDEBAR_OUTLINE,
    YAMD_CMD_SIDEBAR_FILES,
    YAMD_CMD_SIDEBAR_TREE,
    YAMD_CMD_SIDEBAR_SEARCH,
    YAMD_CMD_SIDEBAR_BACKLINKS,
    YAMD_CMD_TOGGLE_DARK,
    YAMD_CMD_TOGGLE_REMOTE_IMAGES,
    YAMD_CMD_CHOOSE_CACHE_DIR,
    YAMD_CMD_SET_CACHE_DIR,
    /* Preferences dialog (image page now, further pages later). */
    YAMD_CMD_PREFERENCES,
    YAMD_CMD_ABOUT,
    /* Help > Check for Updates... (FR-SYS-005): opens the update dialog and
     * queries the release feed in the background. */
    YAMD_CMD_CHECK_UPDATE,
    /* Style commands (docs/03 3.7 "格式" and "段落"): inline toggles and the
     * block heading levels. HEADING_1..HEADING_6 are contiguous, in order, so
     * the command handler can map them to a level with one subtraction. */
    YAMD_CMD_BOLD,
    YAMD_CMD_ITALIC,
    YAMD_CMD_STRIKE,
    YAMD_CMD_CODE,
    YAMD_CMD_LINK,
    /* Image insertion (FR-IMG-001, Ctrl+Shift+I), upload of local images
     * (FR-IMG-008). */
    YAMD_CMD_IMAGE,
    /* Image operations panel (FR-IMG-006/007/008): insert, save rule, root
     * path, upload all and move or copy all images. */
    YAMD_CMD_IMAGE_OPS,
    YAMD_CMD_UPLOAD_IMAGES,
    YAMD_CMD_PARAGRAPH,
    YAMD_CMD_HEADING_1,
    YAMD_CMD_HEADING_2,
    YAMD_CMD_HEADING_3,
    YAMD_CMD_HEADING_4,
    YAMD_CMD_HEADING_5,
    YAMD_CMD_HEADING_6,
    /* Empty fenced code block insertion (FR-CODE-001): Ctrl+Shift+K. */
    YAMD_CMD_CODE_BLOCK,
    /* Table insertion (FR-TBL-001): Ctrl+T opens the size dialog and
     * inserts the table's source at the caret. */
    YAMD_CMD_TABLE,
    /* Table editing (FR-TBL-004/006): row and column insertion/deletion and
     * moving a body row with Alt+Up/Down. */
    YAMD_CMD_TABLE_INSERT_ROW,
    YAMD_CMD_TABLE_DELETE_ROW,
    YAMD_CMD_TABLE_INSERT_COL,
    YAMD_CMD_TABLE_DELETE_COL,
    YAMD_CMD_TABLE_MOVE_ROW_UP,
    YAMD_CMD_TABLE_MOVE_ROW_DOWN,
    /* Typora default accelerators whose actions were not yet commands
     * (docs/03 §3.8.1, FR-CMD-001). Appended so existing command ids stay put. */
    YAMD_CMD_UNDERLINE,
    YAMD_CMD_QUOTE,
    YAMD_CMD_MATH_BLOCK,
    YAMD_CMD_ORDERED_LIST,
    YAMD_CMD_UNORDERED_LIST,
    YAMD_CMD_INDENT,
    YAMD_CMD_OUTDENT,
    YAMD_CMD_HEADING_PROMOTE,
    YAMD_CMD_HEADING_DEMOTE,
    YAMD_CMD_CLEAR_FORMAT,
    YAMD_CMD_SELECT_LINE,
    YAMD_CMD_SELECT_WORD,
    YAMD_CMD_DELETE_WORD,
    YAMD_CMD_SELECT_STYLE_RANGE,
    YAMD_CMD_JUMP_TO_SELECTION,
    YAMD_CMD_ZOOM_RESET,
    YAMD_CMD_ZOOM_IN,
    YAMD_CMD_ZOOM_OUT,
    /* Round 186 additions: appended before YAMD_CMD_COUNT so existing ids
     * stay stable. */
    YAMD_CMD_PASTE_PLAIN,
    YAMD_CMD_COPY_MARKDOWN,
    YAMD_CMD_COPY_HTML,
    YAMD_CMD_COPY_UNSTYLED,
    YAMD_CMD_COPY_PLAIN,
    YAMD_CMD_REVERT,
    YAMD_CMD_FULLSCREEN,
    YAMD_CMD_ALWAYS_ON_TOP,
    YAMD_CMD_CODE_INDENT,
    /* FR-IMG-004: per-document network image loading toggle. */
    YAMD_CMD_DOC_REMOTE_IMAGES,
    /* Interactive CUI board viewer for a flowchart diagram block. */
    YAMD_CMD_DIAGRAM_BOARD,
    /* FR-CMD-003: command palette modal (Step 09). */
    YAMD_CMD_COMMAND_PALETTE,
    /* Sentinel: one past the last command, for tables indexed by command id. */
    YAMD_CMD_COUNT
} yamd_command;

/* Kept as the name the shell and app sources already use. */
typedef yamd_command yamd_shell_command;

typedef enum yamd_cmd_menu {
    YAMD_CMD_MENU_NONE = 0,
    YAMD_CMD_MENU_FILE,
    YAMD_CMD_MENU_EDIT,
    YAMD_CMD_MENU_VIEW,
    YAMD_CMD_MENU_FORMAT,
    YAMD_CMD_MENU_EXPORT,
    YAMD_CMD_MENU_HELP,
    YAMD_CMD_MENU_END
} yamd_cmd_menu;

enum {
    YAMD_CMD_IN_MENU = 1u << 0,
    YAMD_CMD_IN_CONTEXT = 1u << 1
};

/* The right-click menu depends on the block under the pointer (docs/03
 * §3.6.4). These are the three capabilities a block offers; a command lists
 * the bitmask of them it can act on. */
typedef enum yamd_cmd_context {
    YAMD_CMD_CTX_TEXT = 1u << 0,   /* top-level paragraph or heading */
    YAMD_CMD_CTX_INLINE = 1u << 1, /* list or quote: inline commands only */
    YAMD_CMD_CTX_CLIP = 1u << 2,   /* code and other blocks: clipboard only */
    YAMD_CMD_CTX_TABLE = 1u << 3,  /* table: inline commands plus row/column edits */
    YAMD_CMD_CTX_DIAGRAM = 1u << 4 /* diagram code block: open on interactive board */
} yamd_cmd_context;

/* Enabled state: ALWAYS is unconditional; the others ask the document, the
 * selection, the clipboard or the undo history. LATER is a documented command
 * whose behaviour belongs to a later milestone, so its item is greyed out. */
typedef enum yamd_cmd_avail {
    YAMD_CMD_AVAIL_ALWAYS = 0,
    YAMD_CMD_AVAIL_PATH,
    YAMD_CMD_AVAIL_SELECTION,
    YAMD_CMD_AVAIL_CLIPBOARD,
    YAMD_CMD_AVAIL_UNDO,
    YAMD_CMD_AVAIL_REDO,
    YAMD_CMD_AVAIL_EXPORT_ITEM, /* export format hidden from the custom menu */
    YAMD_CMD_AVAIL_LATER
} yamd_cmd_avail;

typedef enum yamd_cmd_checked {
    YAMD_CMD_CHECK_NONE = 0,
    YAMD_CMD_CHECK_SOURCE_MODE,
    YAMD_CMD_CHECK_DARK_MODE,
    YAMD_CMD_CHECK_REMOTE_IMAGES,
    YAMD_CMD_CHECK_SIDEBAR_VISIBLE,
    YAMD_CMD_CHECK_SIDEBAR_OUTLINE,
    YAMD_CMD_CHECK_SIDEBAR_FILES,
    YAMD_CMD_CHECK_SIDEBAR_TREE,
    YAMD_CMD_CHECK_READ_ONLY,
    YAMD_CMD_CHECK_FOCUS_MODE,
    YAMD_CMD_CHECK_TYPEWRITER_MODE,
    YAMD_CMD_CHECK_TYPEWRITER_STRICT,
    YAMD_CMD_CHECK_FULLSCREEN,
    YAMD_CMD_CHECK_ALWAYS_ON_TOP,
    YAMD_CMD_CHECK_DOC_REMOTE_IMAGES,
    YAMD_CMD_CHECK_SIDEBAR_BACKLINKS
} yamd_cmd_checked;

typedef struct yamd_cmd_entry {
    yamd_command id;
    const char *label;
    const char *shortcut;     /* printed label, NULL when the command has none */
    yamd_cmd_menu menu;       /* menu bar menu, NONE for a context-only command */
    unsigned place;           /* YAMD_CMD_IN_MENU / YAMD_CMD_IN_CONTEXT */
    int group;                /* changes inside a menu draw a separator */
    yamd_cmd_avail avail;
    yamd_cmd_checked checked;
    unsigned context;         /* YAMD_CMD_CTX_* bits, for the context menu */
} yamd_cmd_entry;

extern const yamd_cmd_entry yamd_cmd_table[];
extern const size_t yamd_cmd_table_count;

/* The row for an id, or NULL when the table has none. */
const yamd_cmd_entry *yamd_cmd_find(yamd_command id);

/* Does this row appear in the right-click menu of a block offering `ctx`? */
int yamd_cmd_in_context(const yamd_cmd_entry *entry, yamd_cmd_context ctx);

/* Does this command change the document's text or write it? These are the rows
 * disabled while the document is read-only (FR-WYS-019, FR-FILE-010). */
int yamd_cmd_modifies(yamd_command id);

/* The export format index (0..8, yamd_export_format order) of an export item
 * command, or -1 when `id` is not one of them. `yamd_cmd_for_export_format` is
 * the reverse (YAMD_CMD_NONE for an out-of-range format). */
int yamd_cmd_export_format(yamd_command id);
yamd_command yamd_cmd_for_export_format(int format);

/* Stable kebab-case name of a command, used as the key in keybindings.jsonc
 * (FR-CMD-002, docs/03 §3.8.4): "save", "heading-1", "toggle-dark". NULL for
 * an unknown id. `yamd_cmd_from_name` is the exact reverse (NULL-safe, returns
 * YAMD_CMD_NONE when no command has that name). */
const char *yamd_cmd_name(yamd_command id);
yamd_command yamd_cmd_from_name(const char *name);

#endif /* YAMD_CORE_CMD_H */
