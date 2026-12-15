"""Mutations for Delete symmetry and Tab/indent rules (TC-WYS-007b/010).

Run from anywhere:  python tools/mutate/mutate39.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

RULES = "src/core/edit_rules.c"
FILES = [RULES]

MUTATIONS = [
    (
        "deletekeepheadingmarker",
        RULES,
        "            size_t target = nb->type == YAMD_MD_HEADING ? nb->content_start : nb->start;",
        "            size_t target = nb->start;",
        "TC-WYS-007b",
        "a heading absorbed by the paragraph before it keeps its marker on the next line",
    ),
    (
        "deletenolistmerge",
        RULES,
        "        if (nb && nb->type == YAMD_MD_ITEM) {",
        "        if (nb && nb->type == YAMD_MD_TABLE) {",
        "TC-WYS-007b",
        "Delete at the end of a list item no longer merges the next item",
    ),
    (
        "deletoquoteonlynewline",
        RULES,
        "    if (caret < npfx) return replace_with(doc, caret, npfx, \"\", 0, caret);",
        "    if (caret < npfx) return replace_with(doc, caret, caret + 1, \"\", 0, caret);",
        "TC-WYS-007b",
        "Delete at a quote line end removes only the newline and leaves the next '>' marker",
    ),
    (
        "deletetablecross",
        RULES,
        "    if (caret >= cell->end) return 0;\n"
        "    to = yamd_grapheme_next(src, doc->len, caret);\n"
        "    if (to > cell->end) to = cell->end;",
        "    to = yamd_grapheme_next(src, doc->len, caret);",
        "TC-WYS-007b",
        "Delete at a table cell end crosses the pipe into the padding",
    ),
    (
        "tabnestedasoutermost",
        RULES,
        "            nested = ls < item->start;",
        "            nested = 0;",
        "TC-WYS-010",
        "a nested item is treated as outermost on Shift+Tab and loses its marker instead of one indent level",
    ),
    (
        "tabitemstepone",
        RULES,
        "        size_t step = item->padding > 0 ? (size_t)item->padding : 2;",
        "        size_t step = 1;",
        "TC-WYS-010",
        "list Tab/Shift+Tab steps one space instead of the item's padding",
    ),
    (
        "tabparaspace",
        RULES,
        '        return yamd_doc_insert(doc, "\\t", 1) ? 1 : 0;',
        '        return yamd_doc_insert(doc, " ", 1) ? 1 : 0;',
        "TC-WYS-010",
        "paragraph Tab inserts a space rather than a tab",
    ),
    (
        "tabcodeoutdentcaret",
        RULES,
        "    return replace_with(doc, ls, ls + rm, NULL, 0, caret > ls + rm ? caret - rm : ls);",
        "    return replace_with(doc, ls, ls + rm, NULL, 0, caret);",
        "TC-WYS-010",
        "code Shift+Tab removes the indent but leaves the caret at the old offset",
    ),
    (
        "tabouterwithoutbreak",
        RULES,
        "                ok = yamd_doc_replace(doc, ls, content, brk, bl);",
        "                ok = yamd_doc_replace(doc, ls, content, brk, 0);",
        "TC-WYS-010",
        "outdenting the second item removes its marker without the blank line that ends the list",
    ),
    (
        "taboutdentonespace",
        RULES,
        "                    while (rm < step && lstart + rm < lend && src[lstart + rm] == ' ')\n"
        "                        rm++;",
        "                    while (rm < 1 && lstart + rm < lend && src[lstart + rm] == ' ')\n"
        "                        rm++;",
        "TC-WYS-010",
        "list Shift+Tab removes only one space of an indent level",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
