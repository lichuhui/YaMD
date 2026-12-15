"""Mutations for batch formatting across table cells (TC-WYS-035).

Run from anywhere:  python tools/mutate/mutate30.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FORMAT = "src/core/format.c"
FILES = [FORMAT]

MUTATIONS = [
    (
        "noendclamp",
        FORMAT,
        "        size_t pb = b < node->end ? b : node->end;",
        "        size_t pb = b;",
        "TC-WYS-035",
        "a cell's piece runs past the cell boundary into the pipe",
    ),
    (
        "wrapforward",
        FORMAT,
        "        for (i = count; i-- > 0;) {\n"
        "            size_t open_len = 0, close_len = 0;\n"
        "            if (nodes[i]) continue;",
        "        for (i = 0; i < count; i++) {\n"
        "            size_t open_len = 0, close_len = 0;\n"
        "            if (nodes[i]) continue;",
        "TC-WYS-035",
        "pieces are wrapped left-to-right so later offsets are stale",
    ),
    (
        "unwrapforward",
        FORMAT,
        "        for (i = count; i-- > 0;) {\n"
        "            size_t cs = 0, ce = 0;",
        "        for (i = 0; i < count; i++) {\n"
        "            size_t cs = 0, ce = 0;",
        "TC-WYS-035",
        "pieces are unwrapped left-to-right so later offsets are stale",
    ),
    (
        "mapincludeclose",
        FORMAT,
        "    if (x <= b) return x + open_len;",
        "    if (x < b) return x + open_len;",
        "TC-WYS-035",
        "a selection ending at the piece end is pushed past the closing marker",
    ),
    (
        "dirforward",
        FORMAT,
        "    int forward = doc->caret >= doc->anchor;",
        "    int forward = 1;",
        "TC-WYS-035",
        "a reversed selection comes back in forward order",
    ),
    (
        "wrapstyled",
        FORMAT,
        "            if (nodes[i]) continue;",
        "            if (nodes[i] && nodes[i] == pieces[i].leaf) continue;",
        "TC-WYS-035",
        "a mixed selection wraps the cell that is already styled",
    ),
    (
        "allstyledfirstonly",
        FORMAT,
        "        if (!nodes[i]) all_styled = 0;",
        "        if (i == 0 && !nodes[i]) all_styled = 0;",
        "TC-WYS-035",
        "only the first cell decides whether the batch unwraps",
    ),
    (
        "perpieceundo",
        FORMAT,
        "            if (!fmt_wrap(doc, src, pieces[i].a, pieces[i].b, 0, kind, 0, &open_len,\n"
        "                          &close_len)) {",
        "            if (!fmt_wrap(doc, src, pieces[i].a, pieces[i].b, 0, kind, 1, &open_len,\n"
        "                          &close_len)) {",
        "TC-WYS-035",
        "each piece ends its own transaction so one undo leaves half the batch",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
