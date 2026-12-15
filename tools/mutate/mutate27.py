"""Mutations for the inline-style and heading commands, and style-internal
input (TC-WYS-030, TC-WYS-031, TC-WYS-032).

Run from anywhere:  python tools/mutate/mutate27.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FORMAT = "src/core/format.c"
APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
FILES = [FORMAT, APP, SHELL]

MUTATIONS = [
    (
        "nowrapselect",
        FORMAT,
        "            doc->anchor = a + open_len;\n"
        "            doc->caret = b + open_len;\n",
        "            doc->anchor = a;\n"
        "            doc->caret = a;\n",
        "TC-WYS-031",
        "wrapping collapses the selection instead of leaving it on the text",
    ),
    (
        "keepclose",
        FORMAT,
        "    ok = yamd_doc_replace(doc, ce, node->end, NULL, 0);",
        "    ok = yamd_doc_replace(doc, ce, ce, NULL, 0);",
        "TC-WYS-031",
        "unwrapping removes only the opening marker",
    ),
    (
        "caretunmap",
        FORMAT,
        "        doc->caret = fmt_map_removed(old_caret, node->start, cs, ce, node->end);",
        "        doc->caret = old_caret;",
        "TC-WYS-031",
        "the caret is not mapped back after removing the markers",
    ),
    (
        "nopad",
        FORMAT,
        "            if (src[a] == '`' || src[b - 1] == '`' || (edge_space && !all_space)) pad = 1;",
        "            if (src[a] == '\\0' && edge_space) pad = 1;",
        "TC-WYS-031",
        "a code span touching a backtick or space gets no padding space",
    ),
    (
        "ticksalways1",
        FORMAT,
        "        size_t ticks = collapsed ? 1 : fmt_longest_run(src, a, b, '`') + 1;",
        "        size_t ticks = collapsed ? 1 : fmt_longest_run(src, a, b, '`') * 0 + 1;",
        "TC-WYS-031",
        "the code fence is one backtick even when the content holds one",
    ),
    (
        "emptywant1",
        FORMAT,
        "    size_t want = (kind == YAMD_FORMAT_BOLD || kind == YAMD_FORMAT_STRIKE) ? 2 : 1;",
        "    size_t want = 1;",
        "TC-WYS-031",
        "the empty bold pair is read as one star and cannot be removed",
    ),
    (
        "nostylecaret",
        FORMAT,
        "    if (collapsed) return (a >= node->start && a <= node->end) ? node : NULL;",
        "    if (collapsed) return NULL;",
        "TC-WYS-031",
        "a caret inside existing bold is not recognised as styled",
    ),
    (
        "nostylesel",
        FORMAT,
        "    return (node->start <= a && b <= node->end) ? node : NULL;",
        "    return NULL;",
        "TC-WYS-031",
        "a selection inside existing bold is not recognised as styled",
    ),
    (
        "emptycaret",
        FORMAT,
        "        if (ok) doc->caret = doc->anchor = a + open_len;",
        "        if (ok) doc->caret = doc->anchor = a;",
        "TC-WYS-031",
        "the caret is left before the inserted pair, not between the halves",
    ),
    (
        "noremap",
        FORMAT,
        "    else res = (long)x + delta;",
        "    else res = (long)x + delta * 0;",
        "TC-WYS-032",
        "the caret does not move with the heading marker change",
    ),
    (
        "prefixinsert",
        FORMAT,
        "    if (yamd_doc_replace(doc, start, start + old_len, prefix, new_len)) {",
        "    if (yamd_doc_replace(doc, start, start, prefix, new_len)) {",
        "TC-WYS-032",
        "a heading level change inserts the new marker instead of replacing it",
    ),
    (
        "codeheading",
        FORMAT,
        "    if (!block || (block->type != YAMD_MD_PARAGRAPH && block->type != YAMD_MD_HEADING)) {",
        "    if (!block || (block->type == YAMD_MD_DOCUMENT)) {",
        "TC-WYS-032",
        "heading commands rewrite blocks that are not paragraphs or headings",
    ),
    (
        "applevel",
        APP,
        "        int level = cmd == YAMD_CMD_PARAGRAPH ? 0 : (int)(cmd - YAMD_CMD_HEADING_1) + 1;",
        "        int level = cmd == YAMD_CMD_PARAGRAPH ? 0 : 1;",
        "TC-WYS-032",
        "every heading shortcut applies heading level 1",
    ),
    (
        "noboldkey",
        SHELL,
        "    { CUI_MOD_PRIMARY, CUI_KEY_B, YAMD_CMD_BOLD },\n",
        "",
        "TC-WYS-031",
        "Ctrl+B is not an accelerator",
    ),
    (
        "nocodeshift",
        SHELL,
        "    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_GRAVE, YAMD_CMD_CODE },",
        "    { CUI_MOD_PRIMARY, CUI_KEY_GRAVE, YAMD_CMD_CODE },",
        "TC-WYS-031",
        "Ctrl+Shift+` is listed without Shift, so the modifier does not match",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
