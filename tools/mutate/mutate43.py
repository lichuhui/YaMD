"""Mutations for the input-method commit path (TC-WYS-016).

Run from anywhere:  python tools/mutate/mutate43.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

UI = "src/shell/ui_cui.c"
SHELL = "src/shell/shell.c"
CUI = "third_party/cui/src/cui_core.c"
FILES = [UI, SHELL, CUI]

MUTATIONS = [
    (
        "imecapturedropped",
        UI,
        "        yamd_ui_push_text(ui, ev->text);\n        return true;",
        "        (void)ev->text;\n        return true;",
        "TC-WYS-016",
        "committed IME text is captured but never queued",
    ),
    (
        "imerectwrongx",
        UI,
        "    cui_set_text_input_rect(ui->ctx, (cui_rect){x, y, w, h});",
        "    cui_set_text_input_rect(ui->ctx, (cui_rect){x + 1.0f, y, w, h});",
        "TC-WYS-016",
        "the candidate rectangle is reported one point to the right",
    ),
    (
        "candrectfocusinverted",
        SHELL,
        "    if (!cui_component_has_input(yamd_ui_ctx(ui), (cui_id)shell->canvas_id)) return;",
        "    if (cui_component_has_input(yamd_ui_ctx(ui), (cui_id)shell->canvas_id)) return;",
        "TC-WYS-016",
        "the candidate rectangle is skipped while the canvas has focus",
    ),
    (
        "candrectrenderx",
        SHELL,
        "        x = rect.x + (float)gx;",
        "        x = rect.x;",
        "TC-WYS-016",
        "the rendered view reports the canvas edge instead of the caret x",
    ),
    (
        "candrectsourcex",
        SHELL,
        "        x = rect.x + shell->editor.caret_x;",
        "        x = rect.x;",
        "TC-WYS-016",
        "the source view reports the canvas edge instead of the caret x",
    ),
    (
        "candrectheight",
        SHELL,
        "        h = (float)gh;",
        "        h = 20.0f;",
        "TC-WYS-016",
        "the rendered candidate rectangle ignores the run's height",
    ),
    (
        "cuiplatformnorect",
        CUI,
        "    ui->platform.set_text_input_rect(ui->platform.user, caret);",
        "    (void)caret;",
        "TC-WYS-016",
        "cui_set_text_input_rect never reaches the platform hook",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
