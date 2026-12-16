"""Mutations for M6 table editing loops 4-6 (TC-TBL-004 / 005 / 006):
row and column insertion/deletion through the core table model and the
table's context menu, the column-boundary drag in doc_view/shell/app, and
moving a body row with Alt+Up/Down."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

TABLE = "src/core/table.c"
CMD = "src/core/cmd.c"
SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
DOC_VIEW = "src/shell/doc_view.c"
FILES = [TABLE, CMD, SHELL, APP, DOC_VIEW]

MUTATIONS = [
    (
        "locate_body_row_off_by_one",
        TABLE,
        "    else r = use_li - 1;\n",
        "    else r = use_li;\n",
        "TC-TBL-004",
        "a caret in a body row is located as the next data row",
    ),
    (
        "emit_caret_off_by_one",
        TABLE,
        "    caret = tbl_utf8_floor(b.data, cell_off + caret_intra, cell_off);\n",
        "    caret = tbl_utf8_floor(b.data, cell_off + caret_intra + 1, cell_off);\n",
        "TC-TBL-004",
        "the rebuilt table's caret is one byte past the cell's content start",
    ),
    (
        "emit_tail_dropped",
        TABLE,
        "    t->tail = end > start && (src[end - 1] == '\\n' || src[end - 1] == '\\r');\n",
        "    t->tail = 0;\n",
        "TC-TBL-004",
        "rebuilding a table drops the newline that ended its last row",
    ),
    (
        "insert_row_below_wrong_slot",
        TABLE,
        "        body_ins = r; /* body slot before which the new row goes; r = bodies after */\n",
        "        body_ins = r - 1; /* body slot before which the new row goes; r = bodies after */\n",
        "TC-TBL-004",
        "Ctrl+Enter inserts the new row above the caret's row instead of below",
    ),
    (
        "insert_row_above_header_keeps_body",
        TABLE,
        "        tbl_copy_line(&t, 0, &out[2], 0);\n",
        "        tbl_copy_line(&t, 2, &out[2], 0);\n",
        "TC-TBL-004",
        "inserting above the header loses the old header row",
    ),
    (
        "delete_row_header_not_promoted",
        TABLE,
        "        tbl_copy_line(&t, 2, &out[0], 0);\n",
        "        tbl_copy_line(&t, 0, &out[0], 0);\n",
        "TC-TBL-004",
        "deleting the header row keeps the old header instead of promoting the body",
    ),
    (
        "delete_row_caret_not_neighbor",
        TABLE,
        "        caret_line = tbl_data_line(r - 1);\n",
        "        caret_line = tbl_data_line(r);\n",
        "TC-TBL-004",
        "after deleting a body row the caret does not move to the previous row",
    ),
    (
        "insert_col_right_becomes_left",
        TABLE,
        "    p = right ? c + 1 : c;\n",
        "    p = c;\n",
        "TC-TBL-004",
        "Insert column right inserts before the caret's column",
    ),
    (
        "insert_col_delim_new_cell_empty",
        TABLE,
        "            if (j == p) {\n"
        "                out[l].cell[j].ptr = delim ? k_dashes : k_empty;\n",
        "            if (j == p) {\n"
        "                out[l].cell[j].ptr = k_empty;\n",
        "TC-TBL-004",
        "the new column's delimiter cell has no dashes",
    ),
    (
        "delete_col_copies_wrong_cell",
        TABLE,
        "            int src_c = j < c ? j : j + 1;\n",
        "            int src_c = j;\n",
        "TC-TBL-004",
        "deleting a column copies the deleted column's cell over its neighbour",
    ),
    (
        "move_row_no_swap",
        TABLE,
        "        int src = i == b ? target : (i == target ? b : i);\n",
        "        int src = i;\n",
        "TC-TBL-006",
        "moving a row rebuilds the table in the original order",
    ),
    (
        "move_row_direction_reversed",
        TABLE,
        "    target = b + (dir > 0 ? 1 : -1);\n",
        "    target = b - (dir > 0 ? 1 : -1);\n",
        "TC-TBL-006",
        "Alt+Down moves the row up and Alt+Up moves it down",
    ),
    (
        "resize_delta_sign",
        TABLE,
        "    delta = dx * (double)total / width;\n",
        "    delta = -dx * (double)total / width;\n",
        "TC-TBL-005",
        "dragging the boundary right makes the left column narrower",
    ),
    (
        "resize_left_colon_dropped",
        TABLE,
        "    *left = l;\n    *right = r;\n    *dashes = n;\n",
        "    *left = 0;\n    *right = r;\n    *dashes = n;\n",
        "TC-TBL-005",
        "rewriting the delimiter row drops left-alignment colons",
    ),
    (
        "resize_max_clamp_missing",
        TABLE,
        "    if (new0 > d0 + d1 - 1) new0 = d0 + d1 - 1;\n",
        "    if (new0 > d0 + d1) new0 = d0 + d1;\n",
        "TC-TBL-005",
        "dragging past the neighbour leaves it with zero dashes",
    ),
    (
        "boundary_x_without_padding",
        DOC_VIEW,
        "            edge = DOC_VIEW_PADDING + box->x + row->x + cell->x + cell->w;\n",
        "            edge = box->x + row->x + cell->x + cell->w;\n",
        "TC-TBL-005",
        "the column boundary hit test ignores the document's left padding",
    ),
    (
        "shell_resize_dx_sign",
        SHELL,
        "                    shell->table_resize_pending_dx = dx;\n",
        "                    shell->table_resize_pending_dx = -dx;\n",
        "TC-TBL-005",
        "the dragged column width change is applied in the opposite direction",
    ),
    (
        "context_kind_table_inline",
        SHELL,
        "            case YAMD_MD_TABLE: kind = YAMD_CMD_CTX_TABLE; break;\n",
        "            case YAMD_MD_TABLE: kind = YAMD_CMD_CTX_INLINE; break;\n",
        "TC-TBL-004",
        "a table's context menu drops the table row and column commands",
    ),
    (
        "cmd_delete_col_not_modifies",
        CMD,
        "    case YAMD_CMD_TABLE_INSERT_COL:\n    case YAMD_CMD_TABLE_DELETE_COL:\n",
        "    case YAMD_CMD_TABLE_INSERT_COL:\n",
        "TC-TBL-004",
        "Delete column is not treated as a modifying command in read-only mode",
    ),
    (
        "shortcut_ctrl_enter_wrong_command",
        SHELL,
        "    { CUI_MOD_PRIMARY, CUI_KEY_ENTER, YAMD_CMD_TABLE_INSERT_ROW },\n",
        "    { CUI_MOD_PRIMARY, CUI_KEY_ENTER, YAMD_CMD_TABLE_DELETE_ROW },\n",
        "TC-TBL-004",
        "Ctrl+Enter is bound to Delete row instead of Insert row below",
    ),
    (
        "app_move_down_reversed",
        APP,
        "        else\n            changed = yamd_edit_table_move_row(&app->doc, 1);\n",
        "        else\n            changed = yamd_edit_table_move_row(&app->doc, -1);\n",
        "TC-TBL-006",
        "the Move row down command moves the row up",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
