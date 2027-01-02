#include "core/cmd.h"

#include <string.h>

#define INLINE_CTX ((unsigned)(YAMD_CMD_CTX_TEXT | YAMD_CMD_CTX_INLINE | YAMD_CMD_CTX_TABLE))
#define ANY_CTX ((unsigned)(YAMD_CMD_CTX_TEXT | YAMD_CMD_CTX_INLINE | YAMD_CMD_CTX_CLIP | \
                            YAMD_CMD_CTX_TABLE))
#define TEXT_CTX ((unsigned)YAMD_CMD_CTX_TEXT)
#define CLIP_CTX ((unsigned)YAMD_CMD_CTX_CLIP)
#define TABLE_CTX ((unsigned)YAMD_CMD_CTX_TABLE)

#if defined(__APPLE__)
#define STRIKE_LABEL "Ctrl+Shift+`"
#else
#define STRIKE_LABEL "Alt+Shift+5"
#endif

const yamd_cmd_entry yamd_cmd_table[] = {
    /* File */
    { YAMD_CMD_NEW, "New", "Ctrl+N", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_NEW_WINDOW, "New window", "Ctrl+Shift+N", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_NEW_TAB, "New tab", "Ctrl+Alt+T", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_OPEN, "Open...", "Ctrl+O", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_QUICK_OPEN, "Quick open...", "Ctrl+P", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_REOPEN_CLOSED, "Reopen closed tab", "Ctrl+Shift+T", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_SAVE, "Save", "Ctrl+S", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_SAVE_AS, "Save As...", "Ctrl+Shift+S", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    /* FR-FILE-008: revert to the last saved version on disk. */
    { YAMD_CMD_REVERT, "Revert to saved", NULL, YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_PATH, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT, "Export...", NULL, YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_VISIBLE, "Export visible range...", NULL, YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_PREFERENCES, "Preferences...", "Ctrl+,", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXIT, "Exit", NULL, YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },

    /* Edit. Cut/Copy/Paste also appear in the context menu of every block
     * kind; the styles below come after them in the same table order. */
    { YAMD_CMD_UNDO, "Undo", "Ctrl+Z", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_UNDO, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_REDO, "Redo", "Ctrl+Shift+Z", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_REDO, YAMD_CMD_CHECK_NONE, 0 },
    /* FR-WYS-016: Cut/Copy act on the whole line when there is no selection,
     * so menu items stay enabled without a selection. */
    { YAMD_CMD_CUT, "Cut", "Ctrl+X", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      ANY_CTX },
    { YAMD_CMD_COPY, "Copy", "Ctrl+C", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      ANY_CTX },
    { YAMD_CMD_PASTE, "Paste", "Ctrl+V", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 2, YAMD_CMD_AVAIL_CLIPBOARD, YAMD_CMD_CHECK_NONE,
      ANY_CTX },
    /* FR-CLIP-003: Ctrl+Shift+V pastes plain text only. */
    { YAMD_CMD_PASTE_PLAIN, "Paste as plain text", "Ctrl+Shift+V", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_CLIPBOARD, YAMD_CMD_CHECK_NONE, 0 },
    /* FR-CLIP-002: copy flavour commands. */
    { YAMD_CMD_COPY_MARKDOWN, "Copy Markdown source", NULL, YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_COPY_HTML, "Copy as HTML code", NULL, YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_COPY_UNSTYLED, "Copy without theme styles", NULL, YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_COPY_PLAIN, "Copy plain text only", NULL, YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_FIND, "Find...", "Ctrl+F", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_FIND_NEXT, "Find next", "F3", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_FIND_PREV, "Find previous", "Shift+F3", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_REPLACE, "Replace...", "Ctrl+H", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },

    /* View. The sidebar entries follow docs/03 §3.7: outline, file list,
     * file tree, then show/hide. The search panel has its documented shortcut
     * (Ctrl+Shift+F) and no menu row yet; its panel body arrives with the
     * workspace search loop. */
    { YAMD_CMD_SIDEBAR_OUTLINE, "Outline", "Ctrl+Shift+1", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_SIDEBAR_OUTLINE, 0 },
    { YAMD_CMD_SIDEBAR_FILES, "File list", "Ctrl+Shift+2", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_SIDEBAR_FILES, 0 },
    { YAMD_CMD_SIDEBAR_TREE, "File tree", "Ctrl+Shift+3", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_SIDEBAR_TREE, 0 },
    { YAMD_CMD_SIDEBAR_TOGGLE, "Sidebar", "Ctrl+Shift+L", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_SIDEBAR_VISIBLE, 0 },
    { YAMD_CMD_SIDEBAR_SEARCH, "Search panel", "Ctrl+Shift+F", YAMD_CMD_MENU_VIEW,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_SIDEBAR_BACKLINKS, "Backlinks", NULL, YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_SIDEBAR_BACKLINKS, 0 },
    { YAMD_CMD_COMMAND_PALETTE, "Command Palette", "Ctrl+Shift+P", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_SOURCE_MODE, "Source mode", "Ctrl+/", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_SOURCE_MODE, 0 },
    { YAMD_CMD_FOCUS_MODE, "Focus mode", "F8", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_FOCUS_MODE, 0 },
    { YAMD_CMD_TYPEWRITER_MODE, "Typewriter mode", "F9", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_TYPEWRITER_MODE, 0 },
    { YAMD_CMD_TYPEWRITER_STRICT, "Strict typewriter centering", "Shift+F9", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_TYPEWRITER_STRICT, 0 },
    { YAMD_CMD_FULLSCREEN, "Fullscreen", "F11", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_FULLSCREEN, 0 },
    { YAMD_CMD_ALWAYS_ON_TOP, "Always on top", NULL, YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_ALWAYS_ON_TOP, 0 },
    { YAMD_CMD_READ_ONLY, "Read only mode", "Ctrl+Alt+R", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_READ_ONLY, 0 },
    { YAMD_CMD_TOGGLE_DARK, "Dark mode", NULL, YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_DARK_MODE, 0 },
    { YAMD_CMD_TOGGLE_REMOTE_IMAGES, "Remote images", NULL, YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_REMOTE_IMAGES, 0 },
    { YAMD_CMD_DOC_REMOTE_IMAGES, "Document remote images", NULL, YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_DOC_REMOTE_IMAGES, 0 },
    { YAMD_CMD_CHOOSE_CACHE_DIR, "Image cache folder...", NULL, YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_DIAGRAM_BOARD, "Open Diagram in Board", NULL, YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },

    /* Format */
    { YAMD_CMD_BOLD, "Bold", "Ctrl+B", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      INLINE_CTX },
    { YAMD_CMD_ITALIC, "Italic", "Ctrl+I", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      INLINE_CTX },
    { YAMD_CMD_CODE, "Inline Code", "Ctrl+Shift+`", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      INLINE_CTX },
    { YAMD_CMD_STRIKE, "Strikethrough", STRIKE_LABEL, YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      INLINE_CTX },
    { YAMD_CMD_LINK, "Link", "Ctrl+K", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      INLINE_CTX },
    { YAMD_CMD_IMAGE, "Image", "Ctrl+Shift+I", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_IMAGE_OPS, "Image operations...", NULL, YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_UPLOAD_IMAGES, "Upload images", NULL, YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU, 6, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_HEADING_1, "Heading 1", "Ctrl+1", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      TEXT_CTX },
    { YAMD_CMD_HEADING_2, "Heading 2", "Ctrl+2", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      TEXT_CTX },
    { YAMD_CMD_HEADING_3, "Heading 3", "Ctrl+3", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      TEXT_CTX },
    { YAMD_CMD_HEADING_4, "Heading 4", "Ctrl+4", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      TEXT_CTX },
    { YAMD_CMD_HEADING_5, "Heading 5", "Ctrl+5", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      TEXT_CTX },
    { YAMD_CMD_HEADING_6, "Heading 6", "Ctrl+6", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      TEXT_CTX },
    { YAMD_CMD_PARAGRAPH, "Paragraph", "Ctrl+0", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 4, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,
      TEXT_CTX },
    { YAMD_CMD_CODE_BLOCK, "Code Block", "Ctrl+Shift+K", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU, 5, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_TABLE, "Table", "Ctrl+T", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU, 5, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_TABLE_INSERT_ROW, "Insert row below", "Ctrl+Enter", YAMD_CMD_MENU_NONE,
      YAMD_CMD_IN_CONTEXT, 5, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, TABLE_CTX },
    { YAMD_CMD_TABLE_DELETE_ROW, "Delete row", "Ctrl+Shift+Backspace", YAMD_CMD_MENU_NONE,
      YAMD_CMD_IN_CONTEXT, 5, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, TABLE_CTX },
    { YAMD_CMD_TABLE_INSERT_COL, "Insert column right", NULL, YAMD_CMD_MENU_NONE,
      YAMD_CMD_IN_CONTEXT, 6, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, TABLE_CTX },
    { YAMD_CMD_TABLE_DELETE_COL, "Delete column", NULL, YAMD_CMD_MENU_NONE,
      YAMD_CMD_IN_CONTEXT, 6, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, TABLE_CTX },
    { YAMD_CMD_TABLE_MOVE_ROW_UP, "Move row up", "Alt+Up", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_TABLE_MOVE_ROW_DOWN, "Move row down", "Alt+Down", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },

    /* Typora default accelerators (docs/03 §3.8.1): triggerable by keybinding
     * and listed on the Preferences Shortcuts page; menu=NONE keeps the menu
     * bar layout unchanged. */
    { YAMD_CMD_UNDERLINE, "Underline", "Ctrl+U", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_QUOTE, "Quote", "Ctrl+Shift+Q", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_MATH_BLOCK, "Math block", "Ctrl+Shift+M", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_ORDERED_LIST, "Ordered list", "Ctrl+Shift+[", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_UNORDERED_LIST, "Unordered list", "Ctrl+Shift+]", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_INDENT, "Increase indent", "Ctrl+[", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_OUTDENT, "Decrease indent", "Ctrl+]", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_HEADING_PROMOTE, "Promote heading level", "Ctrl+=", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_HEADING_DEMOTE, "Demote heading level", "Ctrl+-", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_CLEAR_FORMAT, "Clear formatting", "Ctrl+\\", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_CODE_INDENT, "Auto indent code", NULL, YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU, 6, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_SELECT_LINE, "Select line", "Ctrl+L", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_SELECT_WORD, "Select word", "Ctrl+D", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_DELETE_WORD, "Delete word", "Ctrl+Shift+D", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_SELECT_STYLE_RANGE, "Select style range", "Ctrl+E", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_JUMP_TO_SELECTION, "Jump to selection", "Ctrl+J", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_ZOOM_RESET, "Actual size", "Ctrl+Shift+0", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_ZOOM_IN, "Zoom in", "Ctrl+Shift+=", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_ZOOM_OUT, "Zoom out", "Ctrl+Shift+-", YAMD_CMD_MENU_NONE,
      0, 0, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },

    /* Export (FR-IO-010): Export with last settings and the customisable
     * per-format export items. The shell hides items disabled by the export
     * menu settings and swaps in their custom labels. */
    { YAMD_CMD_EXPORT_LAST, "Export with last settings", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_HTML, "HTML", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_EXPORT_ITEM, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_PDF, "PDF", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_EXPORT_ITEM, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_IMAGE, "Image", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_EXPORT_ITEM, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_DOCX, "Word (DOCX)", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_EXPORT_ITEM, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_ODT, "OpenDocument (ODT)", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_EXPORT_ITEM, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_RTF, "RTF", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_EXPORT_ITEM, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_EPUB, "ePub", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_EXPORT_ITEM, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_LATEX, "LaTeX", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_EXPORT_ITEM, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXPORT_MEDIAWIKI, "MediaWiki", NULL, YAMD_CMD_MENU_EXPORT,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_EXPORT_ITEM, YAMD_CMD_CHECK_NONE, 0 },

    /* Help */
    { YAMD_CMD_CHECK_UPDATE, "Check for Updates...", NULL, YAMD_CMD_MENU_HELP,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_ABOUT, "About YaMD", NULL, YAMD_CMD_MENU_HELP,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 }
};

const size_t yamd_cmd_table_count = sizeof yamd_cmd_table / sizeof yamd_cmd_table[0];

const yamd_cmd_entry *yamd_cmd_find(yamd_command id) {
    size_t i;
    for (i = 0; i < yamd_cmd_table_count; i++)
        if (yamd_cmd_table[i].id == id) return &yamd_cmd_table[i];
    return NULL;
}

int yamd_cmd_in_context(const yamd_cmd_entry *entry, yamd_cmd_context ctx) {
    if (!entry || !(entry->place & YAMD_CMD_IN_CONTEXT)) return 0;
    return (entry->context & (unsigned)ctx) != 0;
}

int yamd_cmd_modifies(yamd_command id) {
    switch (id) {
    case YAMD_CMD_SAVE:
    case YAMD_CMD_SAVE_AS:
    case YAMD_CMD_UNDO:
    case YAMD_CMD_REDO:
    case YAMD_CMD_CUT:
    case YAMD_CMD_PASTE:
    case YAMD_CMD_PASTE_PLAIN:
    case YAMD_CMD_REVERT:
    case YAMD_CMD_CODE_INDENT:
    case YAMD_CMD_BOLD:
    case YAMD_CMD_ITALIC:
    case YAMD_CMD_STRIKE:
    case YAMD_CMD_CODE:
    case YAMD_CMD_LINK:
    case YAMD_CMD_IMAGE:
    case YAMD_CMD_UPLOAD_IMAGES:
    case YAMD_CMD_PARAGRAPH:
    case YAMD_CMD_HEADING_1:
    case YAMD_CMD_HEADING_2:
    case YAMD_CMD_HEADING_3:
    case YAMD_CMD_HEADING_4:
    case YAMD_CMD_HEADING_5:
    case YAMD_CMD_HEADING_6:
    case YAMD_CMD_CODE_BLOCK:
    case YAMD_CMD_TABLE:
    case YAMD_CMD_TABLE_INSERT_ROW:
    case YAMD_CMD_TABLE_DELETE_ROW:
    case YAMD_CMD_TABLE_INSERT_COL:
    case YAMD_CMD_TABLE_DELETE_COL:
    case YAMD_CMD_TABLE_MOVE_ROW_UP:
    case YAMD_CMD_TABLE_MOVE_ROW_DOWN:
    case YAMD_CMD_UNDERLINE:
    case YAMD_CMD_QUOTE:
    case YAMD_CMD_MATH_BLOCK:
    case YAMD_CMD_ORDERED_LIST:
    case YAMD_CMD_UNORDERED_LIST:
    case YAMD_CMD_INDENT:
    case YAMD_CMD_OUTDENT:
    case YAMD_CMD_HEADING_PROMOTE:
    case YAMD_CMD_HEADING_DEMOTE:
    case YAMD_CMD_CLEAR_FORMAT:
    case YAMD_CMD_DELETE_WORD:
        return 1;
    default:
        return 0;
    }
}

const char *yamd_cmd_name(yamd_command id) {
    switch (id) {
    case YAMD_CMD_NEW: return "new";
    case YAMD_CMD_NEW_WINDOW: return "new-window";
    case YAMD_CMD_NEW_TAB: return "new-tab";
    case YAMD_CMD_OPEN: return "open";
    case YAMD_CMD_QUICK_OPEN: return "quick-open";
    case YAMD_CMD_SAVE: return "save";
    case YAMD_CMD_SAVE_AS: return "save-as";
    case YAMD_CMD_EXPORT: return "export";
    case YAMD_CMD_EXPORT_VISIBLE: return "export-visible";
    case YAMD_CMD_EXPORT_LAST: return "export-last";
    case YAMD_CMD_EXPORT_HTML: return "export-html";
    case YAMD_CMD_EXPORT_PDF: return "export-pdf";
    case YAMD_CMD_EXPORT_IMAGE: return "export-image";
    case YAMD_CMD_EXPORT_DOCX: return "export-docx";
    case YAMD_CMD_EXPORT_ODT: return "export-odt";
    case YAMD_CMD_EXPORT_RTF: return "export-rtf";
    case YAMD_CMD_EXPORT_EPUB: return "export-epub";
    case YAMD_CMD_EXPORT_LATEX: return "export-latex";
    case YAMD_CMD_EXPORT_MEDIAWIKI: return "export-mediawiki";
    case YAMD_CMD_REOPEN_CLOSED: return "reopen-closed";
    case YAMD_CMD_EXIT: return "exit";
    case YAMD_CMD_UNDO: return "undo";
    case YAMD_CMD_REDO: return "redo";
    case YAMD_CMD_CUT: return "cut";
    case YAMD_CMD_COPY: return "copy";
    case YAMD_CMD_PASTE: return "paste";
    case YAMD_CMD_FIND: return "find";
    case YAMD_CMD_REPLACE: return "replace";
    case YAMD_CMD_FIND_NEXT: return "find-next";
    case YAMD_CMD_FIND_PREV: return "find-previous";
    case YAMD_CMD_SOURCE_MODE: return "source-mode";
    case YAMD_CMD_FOCUS_MODE: return "focus-mode";
    case YAMD_CMD_TYPEWRITER_MODE: return "typewriter-mode";
    case YAMD_CMD_TYPEWRITER_STRICT: return "typewriter-strict";
    case YAMD_CMD_READ_ONLY: return "read-only";
    case YAMD_CMD_SIDEBAR_TOGGLE: return "sidebar-toggle";
    case YAMD_CMD_SIDEBAR_OUTLINE: return "sidebar-outline";
    case YAMD_CMD_SIDEBAR_FILES: return "sidebar-files";
    case YAMD_CMD_SIDEBAR_TREE: return "sidebar-tree";
    case YAMD_CMD_SIDEBAR_SEARCH: return "sidebar-search";
    case YAMD_CMD_SIDEBAR_BACKLINKS: return "sidebar-backlinks";
    case YAMD_CMD_TOGGLE_DARK: return "toggle-dark";
    case YAMD_CMD_TOGGLE_REMOTE_IMAGES: return "toggle-remote-images";
    case YAMD_CMD_CHOOSE_CACHE_DIR: return "choose-cache-dir";
    case YAMD_CMD_SET_CACHE_DIR: return "set-cache-dir";
    case YAMD_CMD_PREFERENCES: return "preferences";
    case YAMD_CMD_ABOUT: return "about";
    case YAMD_CMD_CHECK_UPDATE: return "check-update";
    case YAMD_CMD_BOLD: return "bold";
    case YAMD_CMD_ITALIC: return "italic";
    case YAMD_CMD_STRIKE: return "strike";
    case YAMD_CMD_CODE: return "code";
    case YAMD_CMD_LINK: return "link";
    case YAMD_CMD_IMAGE: return "image";
    case YAMD_CMD_IMAGE_OPS: return "image-ops";
    case YAMD_CMD_UPLOAD_IMAGES: return "upload-images";
    case YAMD_CMD_PARAGRAPH: return "paragraph";
    case YAMD_CMD_HEADING_1: return "heading-1";
    case YAMD_CMD_HEADING_2: return "heading-2";
    case YAMD_CMD_HEADING_3: return "heading-3";
    case YAMD_CMD_HEADING_4: return "heading-4";
    case YAMD_CMD_HEADING_5: return "heading-5";
    case YAMD_CMD_HEADING_6: return "heading-6";
    case YAMD_CMD_CODE_BLOCK: return "code-block";
    case YAMD_CMD_TABLE: return "table";
    case YAMD_CMD_TABLE_INSERT_ROW: return "table-insert-row";
    case YAMD_CMD_TABLE_DELETE_ROW: return "table-delete-row";
    case YAMD_CMD_TABLE_INSERT_COL: return "table-insert-col";
    case YAMD_CMD_TABLE_DELETE_COL: return "table-delete-col";
    case YAMD_CMD_TABLE_MOVE_ROW_UP: return "table-move-row-up";
    case YAMD_CMD_TABLE_MOVE_ROW_DOWN: return "table-move-row-down";
    case YAMD_CMD_UNDERLINE: return "underline";
    case YAMD_CMD_QUOTE: return "quote";
    case YAMD_CMD_MATH_BLOCK: return "math-block";
    case YAMD_CMD_ORDERED_LIST: return "ordered-list";
    case YAMD_CMD_UNORDERED_LIST: return "unordered-list";
    case YAMD_CMD_INDENT: return "increase-indent";
    case YAMD_CMD_OUTDENT: return "decrease-indent";
    case YAMD_CMD_HEADING_PROMOTE: return "promote-heading-level";
    case YAMD_CMD_HEADING_DEMOTE: return "demote-heading-level";
    case YAMD_CMD_CLEAR_FORMAT: return "clear-formatting";
    case YAMD_CMD_SELECT_LINE: return "select-line";
    case YAMD_CMD_SELECT_WORD: return "select-word";
    case YAMD_CMD_DELETE_WORD: return "delete-word";
    case YAMD_CMD_SELECT_STYLE_RANGE: return "select-style-range";
    case YAMD_CMD_JUMP_TO_SELECTION: return "jump-to-selection";
    case YAMD_CMD_ZOOM_RESET: return "actual-size";
    case YAMD_CMD_ZOOM_IN: return "zoom-in";
    case YAMD_CMD_ZOOM_OUT: return "zoom-out";
    case YAMD_CMD_PASTE_PLAIN: return "paste-plain";
    case YAMD_CMD_COPY_MARKDOWN: return "copy-markdown";
    case YAMD_CMD_COPY_HTML: return "copy-html";
    case YAMD_CMD_COPY_UNSTYLED: return "copy-unstyled";
    case YAMD_CMD_COPY_PLAIN: return "copy-plain";
    case YAMD_CMD_REVERT: return "revert";
    case YAMD_CMD_FULLSCREEN: return "fullscreen";
    case YAMD_CMD_ALWAYS_ON_TOP: return "always-on-top";
    case YAMD_CMD_CODE_INDENT: return "code-indent";
    case YAMD_CMD_DOC_REMOTE_IMAGES: return "doc-remote-images";
    case YAMD_CMD_DIAGRAM_BOARD: return "diagram-board";
    case YAMD_CMD_COMMAND_PALETTE: return "command-palette";
    default: return NULL;
    }
}

yamd_command yamd_cmd_from_name(const char *name) {
    int id;
    if (!name || !name[0]) return YAMD_CMD_NONE;
    for (id = (int)YAMD_CMD_NONE + 1; id < (int)YAMD_CMD_COUNT; id++) {
        const char *n = yamd_cmd_name((yamd_command)id);
        if (n && strcmp(n, name) == 0) return (yamd_command)id;
    }
    return YAMD_CMD_NONE;
}

int yamd_cmd_export_format(yamd_command id) {
    if (id < YAMD_CMD_EXPORT_HTML || id > YAMD_CMD_EXPORT_MEDIAWIKI) return -1;
    return (int)id - (int)YAMD_CMD_EXPORT_HTML;
}

yamd_command yamd_cmd_for_export_format(int format) {
    if (format < 0 || format > YAMD_CMD_EXPORT_MEDIAWIKI - YAMD_CMD_EXPORT_HTML)
        return YAMD_CMD_NONE;
    return (yamd_command)((int)YAMD_CMD_EXPORT_HTML + format);
}
