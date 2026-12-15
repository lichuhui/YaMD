"""Mutations for the vertical caret and the source view's click
(TC-SHELL-015, TC-WYS-022, TC-WYS-025).

Run from anywhere:  python tools/mutate/mutate19.py
"""

from runner import run_suite

EDITOR = "src/shell/editor_view.c"
DOCVIEW = "src/shell/doc_view.c"
APP = "src/shell/app.c"
FILES = [EDITOR, DOCVIEW, APP]

MUTATIONS = [
    (
        "nodown",
        APP,
        "        if (ev->key == YAMD_UI_KEY_UP || ev->key == YAMD_UI_KEY_DOWN) {",
        "        if (ev->key == YAMD_UI_KEY_UP && ev->key == YAMD_UI_KEY_DOWN) {",
        "TC-SHELL-015",
        "up and down are not keys the route knows: the caret never leaves its line",
    ),
    (
        "nogoal",
        EDITOR,
        "        view->goal_col = col;",
        "        view->goal_col = 1;",
        "TC-SHELL-015",
        "the column to keep is always the first one",
    ),
    (
        "staleocoal",
        EDITOR,
        "    if (!view->goal_valid || view->goal_caret != doc->caret) {",
        "    if (!view->goal_valid) {",
        "TC-SHELL-015",
        "the goal is never refreshed: a horizontal key leaves a stale column behind",
    ),
    (
        "hitpad",
        EDITOR,
        "    target = x - view->padding;",
        "    target = x;",
        "TC-SHELL-015",
        "the click forgets the canvas padding: the caret lands a word early",
    ),
    (
        "hitwrap",
        EDITOR,
        "    line = (int)floorf((y - view->padding + view->scroll_y) / step) + 1;",
        "    line = (int)floorf((y - view->padding) / step) + 1;",
        "TC-SHELL-015",
        "the click forgets the scroll offset: a scrolled file places the caret by the wrong line",
    ),
    (
        "band",
        DOCVIEW,
        "        if (dir > 0 ? ay > cur : ay < cur) {",
        "        if (dir > 0 ? ay > cur + 40.0 : ay < cur - 40.0) {",
        "TC-WYS-025",
        "a step down does not clear the line band: down never leaves the line",
    ),
    (
        "norunfallback",
        DOCVIEW,
        "    if (yamd_doc_view_caret(view, caret, &x, &y, &h) != 0) {\n"
        "        /* The line has no run - a paragraph that is only a picture. Its block is\n"
        "         * still a line of the layout to step over, and the column it keeps is\n"
        "         * the left edge. Without this the caret would stick above every image. */\n"
        "        y = yamd_lazy_block_top(view->lazy, index);\n"
        "        x = DOC_VIEW_PADDING;\n"
        "    }",
        "    if (yamd_doc_view_caret(view, caret, &x, &y, &h) != 0) return -1;",
        "TC-SHELL-016",
        "a line with no run cannot be stepped over: the caret sticks above every picture",
    ),
    (
        "nofollow",
        DOCVIEW,
        "    for (pass = 0; pass < 2; pass++) {",
        "    for (pass = 0; pass < 0; pass++) {",
        "TC-WYS-022",
        "the follow never scrolls: the caret stays where it was while the view does not move",
    ),
    (
        "clickcol",
        DOCVIEW,
        "    if (!view->goal_valid || view->goal_caret != caret) {\n"
        "        view->goal_x = x;",
        "    if (!view->goal_valid) {\n"
        "        view->goal_x = x;",
        "TC-WYS-025",
        "a click does not become the new column: the next up or down jumps back",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
