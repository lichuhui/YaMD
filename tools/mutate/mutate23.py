"""Mutations for the off-screen caret (TC-SHELL-020, TC-WYS-027).

Run from anywhere:  python tools/mutate/mutate23.py
"""

from runner import run_suite

APP = "src/shell/app.c"
EDITOR = "src/shell/editor_view.c"
SHELL = "src/shell/shell.c"
DOCVIEW = "src/shell/doc_view.c"
FILES = [APP, EDITOR, SHELL, DOCVIEW]

MUTATIONS = [
    (
        "nosrcguard",
        EDITOR,
        "    if (view->caret_visible && view->caret_y >= 0.0f && view->caret_y < view->viewport_h) {",
        "    if (view->caret_visible) {",
        "TC-SHELL-020",
        "the source caret is painted when its line is scrolled above the canvas (the sliver)",
    ),
    (
        "norevealsrc",
        APP,
        "            } else if (!yamd_editor_move_line(&app->shell.editor, &app->doc, dir)) {",
        "            } else if (!yamd_editor_move_line(&app->shell.editor, &app->doc, dir) && 0) {",
        "TC-SHELL-020",
        "Up on the first line leaves the view scrolled away from the caret",
    ),
    (
        "revealwheel",
        APP,
        "        return yamd_editor_scroll_by(&app->shell.editor, delta);",
        "        {\n            int moved = yamd_editor_scroll_by(&app->shell.editor, delta);\n"
        "            yamd_editor_reveal(&app->shell.editor);\n            return moved;\n        }",
        "TC-SHELL-020",
        "the wheel also reveals: a notch is undone by the caret it scrolled away",
    ),
    (
        "norendguard",
        SHELL,
        "    if (y < origin_y || y >= origin_y + shell->view.height) return;",
        "    (void)origin_y;",
        "TC-WYS-027",
        "the rendered caret is painted although its top is above the viewport",
    ),
    (
        "norevealrend",
        APP,
        "                if (yamd_doc_view_move_line(&app->shell.view, app->doc.caret, dir, &at) == 0)\n"
        "                    app->doc.caret = at;\n"
        "                else\n"
        "                    yamd_doc_view_reveal(&app->shell.view);",
        "                if (yamd_doc_view_move_line(&app->shell.view, app->doc.caret, dir, &at) == 0)\n"
        "                    app->doc.caret = at;",
        "TC-WYS-027",
        "Down on the last line leaves the rendered view scrolled away",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
