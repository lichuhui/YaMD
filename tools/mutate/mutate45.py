"""Mutations for the WYS edit-model fuzzer (TC-WYS-019).

Each mutation breaks one thing the fuzzer's invariants cover: the incremental
line-index overlap copy (found by this fuzzer), I8 caret boundaries, I5 undo
completeness, and I3 atom coverage.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

DOC = "src/core/doc.c"
MODEL = "src/core/model.c"
FILES = [DOC, MODEL]

MUTATIONS = [
    (
        "lineindexoverlapdirection",
        DOC,
        "        if (dst < suffix_idx) {\n"
        "            size_t j;\n"
        "            for (j = 0; j < suffix_count; j++)",
        "        if (dst > suffix_idx) {\n"
        "            size_t j;\n"
        "            for (j = 0; j < suffix_count; j++)",
        "TC-WYS-019",
        "the suffix line-start copy uses the wrong order when it shifts left",
    ),
    (
        "leftmovesonebyte",
        DOC,
        "    doc->caret = yamd_grapheme_prev(yamd_doc_text(doc), doc->len, doc->caret);\n"
        "    doc->anchor = doc->caret;\n"
        "}\n"
        "\n"
        "void yamd_doc_right",
        "    doc->caret = doc->caret > 0 ? doc->caret - 1 : 0;\n"
        "    doc->anchor = doc->caret;\n"
        "}\n"
        "\n"
        "void yamd_doc_right",
        "TC-WYS-019",
        "Left steps one byte and can land inside a UTF-8 character (I8)",
    ),
    (
        "undoskipfirstedit",
        DOC,
        "    for (i = t->count; i > 0; i--) {\n"
        "        const yamd_txn_edit *e = &t->edits[i - 1];\n"
        "        if (!apply_raw(doc, e->start, e->start + e->inserted_len, e->removed, e->removed_len)) {",
        "    for (i = t->count; i > 1; i--) {\n"
        "        const yamd_txn_edit *e = &t->edits[i - 1];\n"
        "        if (!apply_raw(doc, e->start, e->start + e->inserted_len, e->removed, e->removed_len)) {",
        "TC-WYS-019",
        "undo skips the first edit of a transaction, so the buffer does not return to the start (I5)",
    ),
    (
        "seammarkergap",
        MODEL,
        "    return atom_push(out, YAMD_ATOM_MARK, start, end, NULL, 0, 0, owner);",
        "    return atom_push(out, YAMD_ATOM_MARK, start, end > start ? end - 1 : end, NULL, 0, 0, owner);",
        "TC-WYS-019",
        "a container marker atom stops one byte early, leaving a gap in I3",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
