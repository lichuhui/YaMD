"""Mutations for the command table, menu bar and context menu (TC-WYS-017).

Run from anywhere:  python tools/mutate/mutate42.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

CMD = "src/core/cmd.c"
SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
FILES = [CMD, SHELL, APP]

MUTATIONS = [
    (
        "contextinvert",
        CMD,
        "    return (entry->context & (unsigned)ctx) != 0;",
        "    return (entry->context & (unsigned)ctx) == 0;",
        "TC-WYS-017",
        "the context filter keeps the commands that do not fit the block",
    ),
    (
        "headinginline",
        CMD,
        "    { YAMD_CMD_HEADING_1, \"Heading 1\", \"Ctrl+1\", YAMD_CMD_MENU_FORMAT,\n"
        "      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,\n"
        "      TEXT_CTX },",
        "    { YAMD_CMD_HEADING_1, \"Heading 1\", \"Ctrl+1\", YAMD_CMD_MENU_FORMAT,\n"
        "      YAMD_CMD_IN_MENU | YAMD_CMD_IN_CONTEXT, 3, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE,\n"
        "      INLINE_CTX },",
        "TC-WYS-017",
        "Heading 1 appears in a table's context menu where it cannot act",
    ),
    (
        "menuignoreschoice",
        SHELL,
        "            if (build_cmd_item(ctx, shell, ui, doc, entry)) chosen = entry->id;\n"
        "        }\n"
        "        cui_menu_bar_menu_end(ctx);",
        "            if (build_cmd_item(ctx, shell, ui, doc, entry)) chosen = YAMD_CMD_NONE;\n"
        "        }\n"
        "        cui_menu_bar_menu_end(ctx);",
        "TC-WYS-017",
        "choosing a menu-bar item returns no command",
    ),
    (
        "contextempty",
        SHELL,
        "        if (!yamd_cmd_in_context(entry, shell->context_kind)) continue;",
        "        if (yamd_cmd_in_context(entry, shell->context_kind)) continue;",
        "TC-WYS-017",
        "the context menu keeps only the commands that do not apply",
    ),
    (
        "contextignorekind",
        SHELL,
        "        if (!yamd_cmd_in_context(entry, shell->context_kind)) continue;",
        "        if (shell->context_kind == 0) continue;",
        "TC-WYS-017",
        "every context menu shows every style row, ignoring the block kind",
    ),
    (
        "laterenabled",
        SHELL,
        "    case YAMD_CMD_AVAIL_LATER: return 1;",
        "    case YAMD_CMD_AVAIL_LATER: return 0;",
        "TC-WYS-017",
        "a later-milestone menu item is enabled",
    ),
    (
        "codeblocktext",
        SHELL,
        "            default: kind = YAMD_CMD_CTX_CLIP; break;",
        "            default: kind = YAMD_CMD_CTX_TEXT; break;",
        "TC-WYS-017",
        "a code block gets the paragraph context menu",
    ),
    (
        "f10captured",
        SHELL,
        "    if (ev->raw == (int)CUI_KEY_F10) return 0;",
        "    if (ev->raw == (int)CUI_KEY_F10) return 1;",
        "TC-WYS-017",
        "F10 is taken by the canvas, so the menu bar never gets it",
    ),
    (
        "undoshortcutwrong",
        SHELL,
        "    { CUI_MOD_PRIMARY, CUI_KEY_Z, YAMD_CMD_UNDO },",
        "    { CUI_MOD_PRIMARY, CUI_KEY_Z, YAMD_CMD_NONE },",
        "TC-WYS-017",
        "Ctrl+Z reports no command",
    ),
    (
        "undocallsredo",
        APP,
        "    case YAMD_CMD_UNDO:\n        if (yamd_doc_undo(&app->doc)) yamd_app_title(app);",
        "    case YAMD_CMD_UNDO:\n        if (yamd_doc_redo(&app->doc)) yamd_app_title(app);",
        "TC-WYS-017",
        "the Undo command calls redo",
    ),
    (
        "redocallsundo",
        APP,
        "    case YAMD_CMD_REDO:\n        if (yamd_doc_redo(&app->doc)) yamd_app_title(app);",
        "    case YAMD_CMD_REDO:\n        if (yamd_doc_undo(&app->doc)) yamd_app_title(app);",
        "TC-WYS-017",
        "the Redo command calls undo",
    ),
    (
        "newkeepspath",
        APP,
        "        if (!yamd_doc_set_path(&app->doc, NULL)) return 0;",
        "        if (!yamd_doc_set_path(&app->doc, app->doc.path)) return 0;",
        "TC-WYS-017",
        "New keeps the old document's path",
    ),
    (
        "choosepickernever",
        APP,
        "        app->shell.cache_picker_open = 1;",
        "        app->shell.cache_picker_open = 0;",
        "TC-WYS-017",
        "the cache-folder command never opens the picker",
    ),
    (
        "aboutmessage",
        APP,
        "        snprintf(app->message, sizeof app->message, \"%s\", yamd_version_line());",
        "        snprintf(app->message, sizeof app->message, \"%s\", \"no version\");",
        "TC-WYS-017",
        "About does not report the version line",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
