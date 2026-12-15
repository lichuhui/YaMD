"""Mutations for the source view's canvas origin (TC-SHELL-011, TC-SHELL-020).

Run from anywhere:  python tools/mutate/mutate32.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

EDITOR = "src/shell/editor_view.c"
FILES = [EDITOR]

MUTATIONS = [
    (
        "textorigin",
        EDITOR,
        "        cui_draw_text(ctx, CUI_FONT_BODY, view->font_size,\n"
        "                      (cui_vec2){ origin_x + line->x, origin_y + line->y }, text_color(),\n"
        "                      base + line->start, (int)len);\n"
        "        yamd_ui_record_text(ui, base + line->start, len, origin_x + line->x,\n"
        "                            origin_y + line->y, view->font_size);",
        "        cui_draw_text(ctx, CUI_FONT_BODY, view->font_size,\n"
        "                      (cui_vec2){ line->x, line->y }, text_color(),\n"
        "                      base + line->start, (int)len);\n"
        "        yamd_ui_record_text(ui, base + line->start, len, line->x, line->y,\n"
        "                            view->font_size);",
        "TC-SHELL-011",
        "source text ignores the canvas origin and is drawn under the menu bar",
    ),
    (
        "caretorigin",
        EDITOR,
        "        cui_draw_rect(ctx,\n"
        "                      (cui_rect){ origin_x + view->caret_x, origin_y + view->caret_y, 2.0f,\n"
        "                                  view->caret_h },\n"
        "                      CUI_CORNERS(1.0f), CUI_COLOR_FOREGROUND);\n"
        "        yamd_ui_record_rect(ui, origin_x + view->caret_x, origin_y + view->caret_y, 2.0f,\n"
        "                            view->caret_h);",
        "        cui_draw_rect(ctx,\n"
        "                      (cui_rect){ view->caret_x, view->caret_y, 2.0f, view->caret_h },\n"
        "                      CUI_CORNERS(1.0f), CUI_COLOR_FOREGROUND);\n"
        "        yamd_ui_record_rect(ui, view->caret_x, view->caret_y, 2.0f, view->caret_h);",
        "TC-SHELL-020",
        "the source caret ignores the canvas origin",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
