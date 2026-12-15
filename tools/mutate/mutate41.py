"""Mutations for task checkbox rendering and click toggle (TC-WYS-011).

Run from anywhere:  python tools/mutate/mutate41.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

RULES = "src/core/edit_rules.c"
VIEW = "src/shell/doc_view.c"
SHELL = "src/shell/shell.c"
RENDER = "src/core/render.c"
LAYOUT = "src/core/layout.c"
FILES = [RULES, VIEW, SHELL, RENDER, LAYOUT]

MUTATIONS = [
    (
        "tasktoggletwice",
        RULES,
        "    else if (src[marker_start + 1] == 'x' || src[marker_start + 1] == 'X') now = ' ';",
        "    else if (src[marker_start + 1] == 'x' || src[marker_start + 1] == 'X') now = 'x';",
        "TC-WYS-011",
        "clicking a checked task leaves it checked",
    ),
    (
        "checkboxhitnever",
        VIEW,
        "    if (box->type == YAMD_BOX_CHECKBOX && x >= ax - 2.0 && x <= ax + box->w + 2.0 &&",
        "    if (box->type == YAMD_BOX_IMAGE && x >= ax - 2.0 && x <= ax + box->w + 2.0 &&",
        "TC-WYS-011",
        "the checkbox hit test never matches a checkbox box",
    ),
    (
        "checkboxtoggleflag",
        SHELL,
        "                    shell->task_toggle_pending = 1;",
        "                    shell->task_toggle_pending = 0;",
        "TC-WYS-011",
        "a checkbox click is never reported to the app",
    ),
    (
        "checkboxtogglewrongoffset",
        RULES,
        "int yamd_edit_toggle_task(yamd_doc *doc, size_t marker_start) {\n"
        "    const char *src;\n"
        "    char now;\n"
        "    int ok;\n",
        "int yamd_edit_toggle_task(yamd_doc *doc, size_t marker_start) {\n"
        "    const char *src;\n"
        "    char now;\n"
        "    int ok;\n"
        "    marker_start = 0;\n",
        "TC-WYS-011",
        "the toggle always checks byte 0 instead of the clicked marker",
    ),
    (
        "checkboxstatebox",
        LAYOUT,
        "        label->checked = item->task == 2;",
        "        label->checked = 0;",
        "TC-WYS-011",
        "a checked task item is drawn with an unchecked box",
    ),
    (
        "checkboxcheckmarkmissing",
        RENDER,
        "    if (box->checked) {",
        "    if (box->checked == 2) {",
        "TC-WYS-011",
        "the checked box paints no inner mark",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
