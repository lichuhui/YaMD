#include "core/cmd.h"

#define INLINE_CTX ((unsigned)(YAMD_CMD_CTX_TEXT | YAMD_CMD_CTX_INLINE))
#define ANY_CTX ((unsigned)(YAMD_CMD_CTX_TEXT | YAMD_CMD_CTX_INLINE | YAMD_CMD_CTX_CLIP))
#define TEXT_CTX ((unsigned)YAMD_CMD_CTX_TEXT)
#define CLIP_CTX ((unsigned)YAMD_CMD_CTX_CLIP)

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
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_PATH, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_SAVE_AS, "Save As...", "Ctrl+Shift+S", YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_EXIT, "Exit", NULL, YAMD_CMD_MENU_FILE,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },

    /* Edit. Cut/Copy/Paste also appear in the context menu of every block
     * kind; the styles below come after them in the same table order. */
    { YAMD_CMD_UNDO, "Undo", "Ctrl+Z", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_UNDO, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_REDO, "Redo", "Ctrl+Shift+Z", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_REDO, YAMD_CMD_CHECK_NONE, 0 },
    { YAMD_CMD_CUT, "Cut", "Ctrl+X", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 2, YAMD_CMD_AVAIL_SELECTION, YAMD_CMD_CHECK_NONE,
      ANY_CTX },
    { YAMD_CMD_COPY, "Copy", "Ctrl+C", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 2, YAMD_CMD_AVAIL_SELECTION, YAMD_CMD_CHECK_NONE,
      ANY_CTX },
    { YAMD_CMD_PASTE, "Paste", "Ctrl+V", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 2, YAMD_CMD_AVAIL_CLIPBOARD, YAMD_CMD_CHECK_NONE,
      ANY_CTX },
    { YAMD_CMD_FIND, "Find...", "Ctrl+F", YAMD_CMD_MENU_EDIT,
      YAMD_CMD_IN_MENU, 3, YAMD_CMD_AVAIL_LATER, YAMD_CMD_CHECK_NONE, 0 },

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
    { YAMD_CMD_SOURCE_MODE, "Source mode", "Ctrl+/", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_SOURCE_MODE, 0 },
    { YAMD_CMD_READ_ONLY, "Read only mode", "Ctrl+Alt+R", YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_READ_ONLY, 0 },
    { YAMD_CMD_TOGGLE_DARK, "Dark mode", NULL, YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_DARK_MODE, 0 },
    { YAMD_CMD_TOGGLE_REMOTE_IMAGES, "Remote images", NULL, YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_REMOTE_IMAGES, 0 },
    { YAMD_CMD_CHOOSE_CACHE_DIR, "Image cache folder...", NULL, YAMD_CMD_MENU_VIEW,
      YAMD_CMD_IN_MENU, 2, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },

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
    { YAMD_CMD_TABLE, "Table", "Ctrl+T", YAMD_CMD_MENU_FORMAT,
      YAMD_CMD_IN_MENU, 5, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },

    /* Help */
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
    case YAMD_CMD_BOLD:
    case YAMD_CMD_ITALIC:
    case YAMD_CMD_STRIKE:
    case YAMD_CMD_CODE:
    case YAMD_CMD_LINK:
    case YAMD_CMD_PARAGRAPH:
    case YAMD_CMD_HEADING_1:
    case YAMD_CMD_HEADING_2:
    case YAMD_CMD_HEADING_3:
    case YAMD_CMD_HEADING_4:
    case YAMD_CMD_HEADING_5:
    case YAMD_CMD_HEADING_6:
    case YAMD_CMD_TABLE:
        return 1;
    default:
        return 0;
    }
}
