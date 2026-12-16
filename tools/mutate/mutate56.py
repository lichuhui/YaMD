"""Mutations for New window (FR-FILE-016: Ctrl+Shift+N and --new-window,
TC-FILE-020, TC-CLI-011, TC-WYS-017)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

CLI = "src/app/cli.c"
APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
CMD = "src/core/cmd.c"
FILES = [CLI, APP, SHELL, CMD]

MUTATIONS = [
    (
        "cli_new_window_not_parsed",
        CLI,
        "        if (strcmp(a, \"--new-window\") == 0) {\n"
        "            cli.new_window = 1;\n",
        "        if (strcmp(a, \"--new-window\") == 0) {\n"
        "            cli.new_window = 0;\n",
        "TC-CLI-011",
        "--new-window is not recorded",
    ),
    (
        "cli_new_window_combos_allowed",
        CLI,
        "    if (cli.new_window && (cli.path || cli.new_file || cli.reopen)) {\n",
        "    if (cli.new_window && cli.trace && (cli.path || cli.new_file || cli.reopen)) {\n",
        "TC-CLI-011",
        "--new-window combined with a file or another mode is accepted",
    ),
    (
        "new_window_marked_later",
        CMD,
        "    { YAMD_CMD_NEW_WINDOW, \"New window\", \"Ctrl+Shift+N\", YAMD_CMD_MENU_FILE,\n"
        "      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_ALWAYS, YAMD_CMD_CHECK_NONE, 0 },\n",
        "    { YAMD_CMD_NEW_WINDOW, \"New window\", \"Ctrl+Shift+N\", YAMD_CMD_MENU_FILE,\n"
        "      YAMD_CMD_IN_MENU, 1, YAMD_CMD_AVAIL_LATER, YAMD_CMD_CHECK_NONE, 0 },\n",
        "TC-WYS-017",
        "New window is disabled in the menu",
    ),
    (
        "new_window_counts_as_edit",
        CMD,
        "    switch (id) {\n"
        "    case YAMD_CMD_SAVE:\n"
        "    case YAMD_CMD_SAVE_AS:\n"
        "    case YAMD_CMD_UNDO:\n",
        "    switch (id) {\n"
        "    case YAMD_CMD_NEW_WINDOW:\n"
        "    case YAMD_CMD_SAVE:\n"
        "    case YAMD_CMD_SAVE_AS:\n"
        "    case YAMD_CMD_UNDO:\n",
        "TC-FILE-020",
        "New window is disabled in read-only mode as if it edited the document",
    ),
    (
        "shortcut_new_window_wrong",
        SHELL,
        "    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_N, YAMD_CMD_NEW_WINDOW },\n",
        "    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_N, YAMD_CMD_NEW },\n",
        "TC-FILE-020",
        "Ctrl+Shift+N maps to New instead of New window",
    ),
    (
        "new_window_skips_launcher",
        APP,
        "        if (app->window_spawn)\n"
        "            ok = app->window_spawn(app->window_spawn_user, err, sizeof err);\n"
        "        else\n",
        "        if (app->window_spawn)\n"
        "            ok = 1;\n"
        "        else\n",
        "TC-FILE-020",
        "New window reports success without asking the launcher",
    ),
    (
        "new_window_success_returns_zero",
        APP,
        "        snprintf(app->message, sizeof app->message, \"Opened a new window\");\n"
        "        return 1;\n",
        "        snprintf(app->message, sizeof app->message, \"Opened a new window\");\n"
        "        return 0;\n",
        "TC-FILE-020",
        "a started new window is reported as a failed command",
    ),
    (
        "new_window_failure_returns_one",
        APP,
        "            yamd_log_write(YAMD_LOG_ERROR, \"%s\", app->message);\n"
        "            return 0;\n"
        "        }\n"
        "        snprintf(app->message, sizeof app->message, \"Opened a new window\");\n",
        "            yamd_log_write(YAMD_LOG_ERROR, \"%s\", app->message);\n"
        "            return 1;\n"
        "        }\n"
        "        snprintf(app->message, sizeof app->message, \"Opened a new window\");\n",
        "TC-FILE-020",
        "a failed new window launch is reported as success",
    ),
    (
        "window_mode_keeps_session_path",
        APP,
        "        app->session_path[0] = '\\0';\n"
        "        app->doc.file_readonly = 0;\n"
        "        app->doc.readonly_user = 0;\n"
        "        app->recovered = 0;\n",
        "        app->doc.file_readonly = 0;\n"
        "        app->doc.readonly_user = 0;\n"
        "        app->recovered = 0;\n",
        "TC-FILE-020",
        "the new window writes the session file on exit",
    ),
    (
        "window_mode_restores_session",
        APP,
        "    if (mode == YAMD_START_WINDOW) {\n",
        "    if (mode == YAMD_START_WINDOW && app->tab_count == 0) {\n",
        "TC-FILE-020",
        "the new window restores the first window's session instead of starting fresh",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
