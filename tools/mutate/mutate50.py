"""Mutations for the tab drag-reordering wiring (TC-FILE-010b).

Each mutation breaks one property the case pins down: the tab strip allowing
reordering, forwarding CUI's move result, the app applying the move, keeping
the active slot's index in step with the move, and carrying a slot's stored
scroll state with it.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
FILES = [APP, SHELL]

MUTATIONS = [
    (
        "no_reorder",
        SHELL,
        "    memset(&opts, 0, sizeof opts);\n"
        "    opts.shortcuts = true;\n"
        "    active = frame->active_tab;",
        "    memset(&opts, 0, sizeof opts);\n"
        "    opts.shortcuts = true;\n"
        "    opts.no_reorder = true;\n"
        "    active = frame->active_tab;",
        "TC-FILE-010b",
        "the tab strip no longer allows drag reordering",
    ),
    (
        "drop_move_result",
        SHELL,
        "    if (res.move_from >= 0 && res.move_to >= 0) {\n"
        "        shell->tab_move_from = res.move_from;\n"
        "        shell->tab_move_to = res.move_to;\n"
        "    }",
        "    if (res.move_from >= 0 && res.move_to >= 0) {\n"
        "        shell->tab_move_from = -1;\n"
        "        shell->tab_move_to = -1;\n"
        "    }",
        "TC-FILE-010b",
        "the tab strip result's move_from/move_to is not forwarded",
    ),
    (
        "no_apply_move",
        APP,
        "        (void)yamd_app_move_tab(app, move_from, move_to);\n",
        "        (void)move_from;\n"
        "        (void)move_to;\n",
        "TC-FILE-010b",
        "the app drains the move request without reordering tabs",
    ),
    (
        "active_not_following_move",
        APP,
        "    if (app->active_tab == from)\n"
        "        app->active_tab = to;\n",
        "    if (app->active_tab == from) {\n"
        "        /* mutated: the active slot no longer follows its move */\n"
        "    }\n",
        "TC-FILE-010b",
        "dragging the active tab leaves its slot index stale",
    ),
    (
        "inactive_crossing_active",
        APP,
        "    else if (from > to && app->active_tab >= to && app->active_tab < from)\n"
        "        app->active_tab++;\n",
        "    else if (from > to && app->active_tab >= to && app->active_tab < from)\n"
        "        app->active_tab--;\n",
        "TC-FILE-010b",
        "moving an inactive tab from the right past the active one shifts it the wrong way",
    ),
    (
        "move_loses_scroll_state",
        APP,
        "    moved = app->tabs[from];\n",
        "    moved = app->tabs[from];\n"
        "    moved.view_scroll = 0.0;\n",
        "TC-FILE-010b",
        "the moved slot loses its stored scroll offset",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
