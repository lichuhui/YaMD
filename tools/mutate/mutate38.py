"""Mutations for the rendered-view Enter/Backspace rule tables (TC-WYS-006/007).

Run from anywhere:  python tools/mutate/mutate38.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

RULES = "src/core/edit_rules.c"
FILES = [RULES]

MUTATIONS = [
    (
        "parasplitonebreak",
        RULES,
        "    return insert_at(doc, caret, buf, 2 * bl, caret + 2 * bl);\n}",
        "    return insert_at(doc, caret, buf, bl, caret + bl);\n}",
        "TC-WYS-006",
        "Enter in the middle of a paragraph inserts one break, so it stays one paragraph",
    ),
    (
        "codeindentlost",
        RULES,
        "    ind = line_indent(src, ls, le);",
        "    ind = 0 * line_indent(src, ls, le);",
        "TC-WYS-006",
        "Enter in a code block starts the new line without the previous line's indent",
    ),
    (
        "headingsplitskeepbreak",
        RULES,
        "        if (rest_is_blank(src, pe, len))\n"
        "            return replace_with(doc, pe, len, buf, 2 * bl, pe + 2 * bl);\n"
        "        return insert_at(doc, pe, buf, 2 * bl, pe + 2 * bl);",
        "        if (rest_is_blank(src, pe, len))\n"
        "            return insert_at(doc, pe, buf, 2 * bl, pe + 2 * bl);\n"
        "        return insert_at(doc, pe, buf, 2 * bl, pe + 2 * bl);",
        "TC-WYS-006",
        "heading Enter after the end of the document leaves an extra trailing break",
    ),
    (
        "orderednumberaccumulates",
        RULES,
        "        int num = 0;\n        i = item->start;",
        "        int num = 1;\n        i = item->start;",
        "TC-WYS-006",
        "new ordered item number starts at 1 and accumulates the first digit, giving 12.",
    ),
    (
        "newtaskchecked",
        RULES,
        '        static const char box[] = "[ ] ";',
        '        static const char box[] = "[x] ";',
        "TC-WYS-006",
        "a new task item is checked instead of unchecked",
    ),
    (
        "sublistappendsplice",
        RULES,
        "    if (item_has_sublist(item) && doc->caret >= pe) {",
        "    if (item_has_sublist(item) && doc->caret >= pe + 1000u) {",
        "TC-WYS-006",
        "Enter at the end of a parent item inserts before its sub-list instead of after the item",
    ),
    (
        "quoteblankstaysmarker",
        RULES,
        "        return replace_with(doc, ls, le, brk, bl, ls + bl);\n"
        "    }\n"
        "    {\n"
        "        size_t seplen = pfx_end - ls;",
        "        return replace_with(doc, ls, le, \"\", 0, ls);\n"
        "    }\n"
        "    {\n"
        "        size_t seplen = pfx_end - ls;",
        "TC-WYS-006",
        "Enter on an empty quote line removes the line instead of leaving a blank line",
    ),
    (
        "paraendnotailtrim",
        RULES,
        "    if (caret >= pe) {\n"
        "        if (pe <= len && rest_is_blank(src, pe, len))\n"
        "            return replace_with(doc, pe, len, buf, 2 * bl, pe + 2 * bl);",
        "    if (caret >= pe) {\n"
        "        if (pe <= len && rest_is_blank(src, pe, len))\n"
        "            return insert_at(doc, caret, buf, 2 * bl, caret + 2 * bl);",
        "TC-WYS-006",
        "paragraph Enter at the end of the document keeps the old trailing break",
    ),
    (
        "emptycelldeleteschar",
        RULES,
        "    if (!cell->first_child && (!cell->literal || cell->literal_len == 0)) return 0;\n"
        "    if (caret <= cell->start) return 0;\n"
        "    from = yamd_grapheme_prev(src, doc->len, caret);\n"
        "    if (from < cell->start) from = cell->start;\n"
        "    if (from >= caret) return 0;",
        "    from = yamd_grapheme_prev(src, doc->len, caret);\n"
        "    (void)cell;\n"
        "    if (from >= caret) return 0;",
        "TC-WYS-007",
        "Backspace in an empty table cell crosses the pipe into the padding",
    ),
    (
        "emptypairboldrejected",
        RULES,
        "    if (ch == '*' && before != 1 && before != 2) return 0;",
        "    if (ch == '*' && before != 3) return 0;",
        "TC-WYS-007",
        "a bold empty pair is no longer removed as a pair",
    ),
    (
        "listseconditemnobreak",
        RULES,
        "        if (item->prev && item->prev->type == YAMD_MD_ITEM)\n"
        "            return replace_with(doc, ls, caret, brk, bl, ls + bl);",
        "        if (item->prev && item->prev->type == YAMD_MD_TABLE)\n"
        "            return replace_with(doc, ls, caret, brk, bl, ls + bl);",
        "TC-WYS-007",
        "removing the marker of a second list item leaves it a lazy continuation",
    ),
    (
        "quoteonlygtremoved",
        RULES,
        "    return replace_with(doc, j - 1, caret, \"\", 0, j - 1);",
        "    return replace_with(doc, ls, ls + 1, \"\", 0, ls);",
        "TC-WYS-007",
        "Backspace at a quote line start removes only '>' and keeps the space",
    ),
    (
        "headingmergetailwrong",
        RULES,
        "                size_t pe = content_tail(src, prev->start, prev->end);\n"
        "                if (pe <= caret) return replace_with(doc, pe, caret, \"\", 0, pe);\n"
        "                return -1;\n"
        "            }\n"
        "            if (node->start < node->content_start)",
        "                size_t pe = prev->end;\n"
        "                if (pe <= caret) return replace_with(doc, pe, caret, \"\", 0, pe);\n"
        "                return -1;\n"
        "            }\n"
        "            if (node->start < node->content_start)",
        "TC-WYS-007",
        "heading joins after the previous paragraph's newline, leaving two lines",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
