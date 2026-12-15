"""Mutations for the source view's scroll (TC-SHELL-010/011).

Each entry breaks one statement the wheel cases are supposed to protect,
rebuilds the test executable, and expects the named case to go red. A mutation
that stays green means the case does not test what its name says.

Run from anywhere:  python tools/mutate/mutate15.py
"""

from runner import run_suite

FILES = ["src/shell/app.c", "src/shell/editor_view.c"]

MUTATIONS = [
    (
        "sign",
        "src/shell/app.c",
        "        const double delta = -(double)ev->dy * 3.0 * line;",
        "        const double delta = (double)ev->dy * 3.0 * line;",
        "TC-SHELL-010",
        "the wheel turns the wrong way: forward becomes backward",
    ),
    (
        "unit",
        "src/shell/app.c",
        "                                ? (double)app->shell.view.layout.font_size *\n"
        "                                      (double)app->shell.view.layout.line_height",
        "                                ? (double)app->shell.editor.font_size *\n"
        "                                      (double)app->shell.editor.line_height",
        "TC-SHELL-010",
        "one notch is three source lines in the reading view too, not three body lines",
    ),
    (
        "nosource",
        "src/shell/app.c",
        "        return yamd_editor_scroll_by(&app->shell.editor, delta);",
        "        return 0;",
        "TC-SHELL-011",
        "the wheel is dropped in the source view, which is what a window opens in",
    ),
    (
        "noclampstart",
        "src/shell/editor_view.c",
        "    if (y < 0.0f) return 0.0f;",
        "    if (y < -1e9f) return 0.0f;",
        "TC-SHELL-011",
        "the offset goes above the first line: a notch back at the top keeps going",
    ),
    (
        "overmax",
        "src/shell/editor_view.c",
        "    return max > 0.0f ? max : 0.0f;",
        "    return max > 0.0f ? max * 2.0f : 0.0f;",
        "TC-SHELL-011",
        "the offset can pass the last line: the document scrolls off the bottom",
    ),
    (
        "alllines",
        "src/shell/editor_view.c",
        "    last = (int)ceilf((view->scroll_y + height - view->padding) / step) + 1;",
        "    last = (int)ceilf((view->scroll_y + height * 200.0f - view->padding) / step) + 1;",
        "TC-SHELL-011",
        "every line in the file is measured each frame, not the windowful",
    ),
    (
        "alwaysfit",
        "src/shell/editor_view.c",
        "    if (view->fitted && view->fitted_caret == doc->caret) return 0;",
        "    if (0) return 0;",
        "TC-SHELL-011",
        "the caret is fitted every frame, so every notch is pulled straight back",
    ),
    (
        "nofit",
        "src/shell/editor_view.c",
        "    if (view->caret_y < view->padding && view->padding + step <= view->viewport_h)\n"
        "        view->scroll_y += view->caret_y - view->padding;\n"
        "    else if (view->caret_y < 0.0f)\n"
        "        view->scroll_y += view->caret_y;",
        "    if (view->caret_y < view->padding - 1e9f && view->padding + step <= view->viewport_h)\n"
        "        view->scroll_y += view->caret_y - view->padding;\n"
        "    else if (view->caret_y < -1e9f)\n"
        "        view->scroll_y += view->caret_y;",
        "TC-SHELL-011",
        "the caret never scrolls itself into view: typing below the fold is invisible",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
