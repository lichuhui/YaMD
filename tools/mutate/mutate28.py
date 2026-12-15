"""Mutations for the inline commands inside table cells (TC-WYS-033).

Run from anywhere:  python tools/mutate/mutate28.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FORMAT = "src/core/format.c"
FILES = [FORMAT]

MUTATIONS = [
    (
        "nocell",
        FORMAT,
        "    if (node->type == YAMD_MD_PARAGRAPH || node->type == YAMD_MD_HEADING ||\n"
        "        node->type == YAMD_MD_TABLE_CELL)\n"
        "        return node;",
        "    if (node->type == YAMD_MD_PARAGRAPH || node->type == YAMD_MD_HEADING)\n"
        "        return node;",
        "TC-WYS-033",
        "a table cell is not a leaf block, so style commands do nothing in it",
    ),
    (
        "cellonlystart",
        FORMAT,
        "    if (node->type == YAMD_MD_PARAGRAPH || node->type == YAMD_MD_HEADING ||\n"
        "        node->type == YAMD_MD_TABLE_CELL)\n"
        "        return node;",
        "    if (node->type == YAMD_MD_PARAGRAPH || node->type == YAMD_MD_HEADING)\n"
        "        return node;\n"
        "    if (node->type == YAMD_MD_TABLE_CELL && offset == node->start)\n"
        "        return node;",
        "TC-WYS-033",
        "only a caret at the cell's first byte finds the cell; caret inside bold does not",
    ),
    (
        "neverunwrap",
        FORMAT,
        "    int all_styled = 1, started = 0, any_edit = 0, ok = 1;",
        "    int all_styled = 0, started = 0, any_edit = 0, ok = 1;",
        "TC-WYS-033",
        "a selected cell already inside the style is never unwrapped",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
