"""Mutations for the window input link (TC-SHELL-009/010).

Each entry breaks one statement the new cases are supposed to protect, rebuilds
the test executable, and expects the named case to go red. A mutation that
stays green means the case does not test what its name says.

Run from anywhere:  python tools/mutate/mutate14.py
"""

from runner import run_suite

FILES = ["src/shell/ui_cui.c", "src/shell/shell.c"]

MUTATIONS = [
    (
        "nocapture",
        "src/shell/ui_cui.c",
        "    cui_set_input_hook(ui->ctx, canvas_id ? capture_window_input : NULL, canvas_id ? ui : NULL);",
        "    cui_set_input_hook(ui->ctx, NULL, NULL);",
        "TC-SHELL-009",
        "the hook is never installed: the window's keys stay with CUI",
    ),
    (
        "always",
        "src/shell/ui_cui.c",
        "    if (!cui_component_has_input(ctx, (cui_id)ui->key_canvas)) return false;",
        "    if (!cui_component_has_input(ctx, (cui_id)ui->key_canvas) && ui->key_canvas == 0) return false;",
        "TC-SHELL-009",
        "capture without asking whether the canvas owns the keyboard",
    ),
    (
        "noinject",
        "src/shell/ui_cui.c",
        "            ui->injecting = 1;\n            cui_input_key(ui->ctx, k, true, mods);",
        "            ui->injecting = 0;\n            cui_input_key(ui->ctx, k, true, mods);",
        "TC-SHELL-009",
        "a declined key is captured again on its way back (runaway queue)",
    ),
    (
        "noregion",
        "src/shell/shell.c",
        "    cui_wheel_region(ctx, (cui_id)yamd_ui_wheel_id(ui), rect);",
        "    cui_wheel_region(ctx, (cui_id)0, rect);",
        "TC-SHELL-010",
        "the canvas registers no wheel region: the notch never targets it",
    ),
    (
        "modifier",
        "src/shell/ui_cui.c",
        "    if (ev->kind == CUI_INPUT_KEY && ev->key == CUI_KEY_NONE) return false;",
        "    if (ev->kind == CUI_INPUT_KEY && ev->key == 0x7fffffff) return false;",
        "TC-SHELL-009",
        "a lone modifier is captured as a key the canvas has no name for",
    ),
    (
        "nofocus",
        "src/shell/shell.c",
        "    if (shell->frames_built == 1) cui_request_component_focus(ctx, (cui_id)canvas_id);",
        "    if (shell->frames_built == 0) cui_request_component_focus(ctx, (cui_id)canvas_id);",
        "TC-SHELL-009",
        "the canvas is never given the keyboard without a click",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
