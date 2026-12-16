"""Mutations for M6 table creation and cell editing (TC-TBL-001 / 002 / 003):
pipe-line Enter conversion, the Ctrl+T Insert Table dialog, the caret in the
first cell, Tab landing on content start, and cell text insertion."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

EDIT_RULES = "src/core/edit_rules.c"
SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
CMD = "src/core/cmd.c"
DOC_VIEW = "src/shell/doc_view.c"
EDITOR_VIEW = "src/shell/editor_view.c"
FILES = [EDIT_RULES, SHELL, APP, CMD, DOC_VIEW, EDITOR_VIEW]

MUTATIONS = [
    (
        "pipe_single_column_converts",
        EDIT_RULES,
        "    if (cols < 2) return 0;\n",
        "    if (cols < 1) return 0;\n",
        "TC-TBL-001",
        "a single-column pipe line is converted into a table",
    ),
    (
        "pipe_multiline_converts",
        EDIT_RULES,
        "    for (i = ls; i < pe; i++)\n"
        "        if (src[i] == '\\n' || src[i] == '\\r') return 0;\n"
        "    cols = pipe_header_cells(src, ls, pe, cell_off, cell_len, 64);\n",
        "    for (i = ls; i < pe; i++)\n"
        "        if (src[i] == '\\0') return 0;\n"
        "    cols = pipe_header_cells(src, ls, pe, cell_off, cell_len, 64);\n",
        "TC-TBL-001",
        "a multi-line paragraph is converted instead of split",
    ),
    (
        "pipe_keeps_indent_prefix",
        EDIT_RULES,
        "    return replace_with(doc, ls, end, buf, n, caret);\n",
        "    return replace_with(doc, para->start, end, buf, n, caret);\n",
        "TC-TBL-001",
        "converting an indented pipe line leaves its leading spaces in place",
    ),
    (
        "pipe_body_caret_off",
        EDIT_RULES,
        "    caret = body_start + 2; /* after \"| \" in the first cell of the body row */\n",
        "    caret = body_start + 1; /* after \"| \" in the first cell of the body row */\n",
        "TC-TBL-001",
        "the caret does not land in the first cell of the new body row",
    ),
    (
        "insert_table_row_count",
        EDIT_RULES,
        "    for (r = 1; r < rows; r++) {\n        memcpy(table + n, brk, bl);\n",
        "    for (r = 2; r < rows; r++) {\n        memcpy(table + n, brk, bl);\n",
        "TC-TBL-001",
        "an inserted 3-row table gets only one body row",
    ),
    (
        "insert_table_prefix_single_break",
        EDIT_RULES,
        "        if (start == 0 || src[start - 1] == '\\n' || src[start - 1] == '\\r') prefix = bl;\n"
        "        else prefix = 2 * bl;\n",
        "        if (start == 0 || src[start - 1] == '\\n' || src[start - 1] == '\\r') prefix = bl;\n"
        "        else prefix = bl;\n",
        "TC-TBL-001",
        "a table inserted after a block without a trailing line break touches it",
    ),
    (
        "insert_table_caret_off",
        EDIT_RULES,
        "    caret = start + prefix + 2;\n",
        "    caret = start + prefix + 1;\n",
        "TC-TBL-001",
        "the inserted table's caret is not in the header's first cell",
    ),
    (
        "dialog_default_rows",
        APP,
        "        app->shell.table_rows = 3;\n",
        "        app->shell.table_rows = 2;\n",
        "TC-TBL-001",
        "the Insert Table dialog's default row count is not 3",
    ),
    (
        "dialog_enter_no_confirm",
        SHELL,
        "    if (cui_key_pressed(ctx, CUI_KEY_ENTER) && shell->table_dialog_open) submit = 1;\n",
        "    /* enter removed by mutation */\n",
        "TC-TBL-001",
        "Enter in the size fields does not confirm the dialog",
    ),
    (
        "dialog_cols_ignored",
        SHELL,
        "        shell->table_pending_cols = cols;\n",
        "        shell->table_pending_cols = 3;\n",
        "TC-TBL-001",
        "the column count typed into the dialog is ignored",
    ),
    (
        "dialog_no_focus",
        SHELL,
        "        cui_focus_id(ctx, cui_make_id(ctx, \"table-rows\"));\n",
        "        (void)0;\n",
        "TC-TBL-001",
        "the Rows field is not focused when the dialog opens",
    ),
    (
        "cmd_table_not_modifies",
        CMD,
        "    case YAMD_CMD_HEADING_6:\n    case YAMD_CMD_TABLE:\n        return 1;\n",
        "    case YAMD_CMD_HEADING_6:\n        return 1;\n    case YAMD_CMD_TABLE:\n        return 0;\n",
        "TC-TBL-001",
        "the Table command is still offered in read-only mode",
    ),
    (
        "append_row_cols_off",
        APP,
        "    cols = (int)pipes + (lead && trail ? -1 : 1);\n",
        "    cols = (int)pipes + (lead && trail ? -1 : 1) - 1;\n",
        "TC-TBL-002",
        "Tab on the last cell adds a row narrower than the table",
    ),
    (
        "next_cell_after_pipe",
        DOC_VIEW,
        "        *out = cells.content_start[i] < cells.seg_end[i] ? cells.content_start[i] : cells.seg_start[i] + 1;\n",
        "        *out = cells.seg_start[i] + 1;\n",
        "TC-TBL-002",
        "Tab lands one byte after the pipe instead of the cell's first text byte",
    ),
    (
        "cell_text_truncated",
        EDITOR_VIEW,
        "int yamd_editor_text(yamd_doc *doc, const char *utf8, size_t len) {\n"
        "    return yamd_doc_insert(doc, utf8, len);\n"
        "}\n",
        "int yamd_editor_text(yamd_doc *doc, const char *utf8, size_t len) {\n"
        "    return yamd_doc_insert(doc, utf8, len > 1 ? len - 1 : len);\n"
        "}\n",
        "TC-TBL-003",
        "typing a multi-byte character in a cell drops its last byte",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
