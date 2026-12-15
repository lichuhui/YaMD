"""Mutations for the vertical walk's two bugs (TC-WYS-025).

Up went to the top of the screen, and the column after a step looked arbitrary.
Both are in how "the next line" is found; these break each half.

Run from anywhere:  python tools/mutate/mutate20.py
"""

from runner import run_suite

DOCVIEW = "src/shell/doc_view.c"
FILES = [DOCVIEW]

MUTATIONS = [
    (
        "upbreak",
        DOCVIEW,
        "        next_line_top(b, 0.0, 0.0, cur, dir, &target, &found);\n    }",
        "        next_line_top(b, 0.0, 0.0, cur, dir, &target, &found);\n"
        "        if (found) break;\n    }",
        "TC-WYS-025",
        "up stops at the first block that has a line above it: the caret jumps to the top of the screen",
    ),
    (
        "updown",
        DOCVIEW,
        "        if (dir > 0 ? ay > cur : ay < cur) {",
        "        if (dir > 0 ? ay < cur : ay > cur) {",
        "TC-WYS-025",
        "the direction is inverted: up moves down",
    ),
    (
        "notnearest",
        DOCVIEW,
        "            if (!*found || (dir > 0 ? ay < *best : ay > *best)) {",
        "            if (!*found) {",
        "TC-WYS-025",
        "the first line found wins instead of the nearest one",
    ),
    (
        "firstboundary",
        DOCVIEW,
        "            if (rel < (prev + here) / 2.0) break;",
        "            if (rel < 1e9) break;",
        "TC-WYS-025",
        "every click and every step lands on the start of the line",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
