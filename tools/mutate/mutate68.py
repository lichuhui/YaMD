"""Mutations for M6 hover toolbar and drag reordering (TC-TBL-007 / TC-TBL-008):
column alignment rewriting, delete table, moving body rows and columns,
cell positioning, the hover hit test and toolbar keep-visible/target rules, and
the row/column drag strips and thresholds in the shell."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

TABLE = "src/core/table.c"
SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
DOC_VIEW = "src/shell/doc_view.c"
FILES = [TABLE, SHELL, APP, DOC_VIEW]

MUTATIONS = [
    (
        "align_center_loses_left_colon",
        TABLE,
        "    want_l = align == 1 || align == 2;\n",
        "    want_l = align == 1;\n",
        "TC-TBL-007",
        "center alignment is written without its left colon",
    ),
    (
        "align_right_loses_colon",
        TABLE,
        "    want_r = align == 2 || align == 3;\n",
        "    want_r = align == 2;\n",
        "TC-TBL-007",
        "right alignment is written without its colon",
    ),
    (
        "align_repeat_not_idempotent",
        TABLE,
        "    if (left[col] == want_l && right[col] == want_r) {\n",
        "    if (left[col] != want_l && right[col] != want_r) {\n",
        "TC-TBL-007",
        "setting an alignment that is already in place reports a change",
    ),
    (
        "delete_table_noop_range",
        TABLE,
        "    ok = yamd_doc_replace(doc, t.start, t.end, NULL, 0);\n",
        "    ok = yamd_doc_replace(doc, t.start, t.start, NULL, 0);\n",
        "TC-TBL-007",
        "Delete table leaves the table's source in place",
    ),
    (
        "move_index_down_skips_shift",
        TABLE,
        "        if (j < to) return j + 1;\n",
        "        if (j < to) return j;\n",
        "TC-TBL-008",
        "moving an item down duplicates it over its neighbour",
    ),
    (
        "move_index_up_skips_shift",
        TABLE,
        "    if (j <= from) return j - 1;\n",
        "    if (j <= from) return j;\n",
        "TC-TBL-008",
        "moving an item up duplicates it over its neighbour",
    ),
    (
        "move_body_row_caret_line_off",
        TABLE,
        "    caret_line = tbl_data_line(to_body + 1);\n",
        "    caret_line = tbl_data_line(to_body);\n",
        "TC-TBL-008",
        "after a row drag the caret lands in the wrong row",
    ),
    (
        "move_col_caret_uses_from_col",
        TABLE,
        "    ok = tbl_emit(doc, &t, out, t.lines, t.cols, 0, to_col, 0);\n",
        "    ok = tbl_emit(doc, &t, out, t.lines, t.cols, 0, from_col, 0);\n",
        "TC-TBL-008",
        "after a column drag the caret lands in the old column",
    ),
    (
        "cell_position_uses_line_end",
        TABLE,
        "    if (col < t.line[line_idx].count) pos = t.line[line_idx].cell[col].start;\n",
        "    if (col < 0 && col < t.line[line_idx].count) pos = t.line[line_idx].cell[col].start;\n",
        "TC-TBL-007",
        "the toolbar's cell lookup always falls back to the line end",
    ),
    (
        "table_hit_ignores_row_y",
        DOC_VIEW,
        "            if (doc_y < top_doc + rb->y || doc_y > top_doc + rb->y + rb->h) continue;\n",
        "            if (doc_y < top_doc || doc_y > top_doc + rb->h) continue;\n",
        "TC-TBL-007",
        "the table hit test ignores the row box's own y offset",
    ),
    (
        "toolbar_not_shown",
        SHELL,
        "    if (!shell->table_hover_valid || shell->table_resize_active || shell->table_drag_armed)\n        return;\n",
        "    if (!shell->table_hover_valid || shell->table_resize_active || shell->table_drag_armed ||\n        shell->table_hover_valid)\n        return;\n",
        "TC-TBL-007",
        "the hover toolbar is never built",
    ),
    (
        "toolbar_center_sends_left_align",
        SHELL,
        "    if (cui_button_ex(ctx, \"Center\", &cb))\n        table_toolbar_request(shell, YAMD_TABLE_OP_ALIGN_CENTER, 2);\n",
        "    if (cui_button_ex(ctx, \"Center\", &cb))\n        table_toolbar_request(shell, YAMD_TABLE_OP_ALIGN_LEFT, 2);\n",
        "TC-TBL-007",
        "the Center button requests left alignment",
    ),
    (
        "toolbar_target_col_hardcoded",
        SHELL,
        "    shell->table_op_col = shell->table_hover_col;\n",
        "    shell->table_op_col = 0;\n",
        "TC-TBL-007",
        "toolbar actions always target column 0 instead of the hovered column",
    ),
    (
        "hover_cleared_over_toolbar",
        SHELL,
        "    if (shell->table_toolbar_shown && shell->table_hover_valid &&\n",
        "    if (shell->table_toolbar_shown && shell->table_hover_valid && shell->table_hover_block < 0 &&\n",
        "TC-TBL-007",
        "moving onto the toolbar clears the hover state so its buttons disappear",
    ),
    (
        "row_drag_strip_too_narrow",
        SHELL,
        "                if (shell->table_hover_row >= 1 && relx >= 0.0 && relx <= 10.0) kind = 1;\n",
        "                if (shell->table_hover_row >= 1 && relx >= 0.0 && relx <= 1.0) kind = 1;\n",
        "TC-TBL-008",
        "the row drag strip misses a press 3 points into the cell padding",
    ),
    (
        "col_drag_strip_too_narrow",
        SHELL,
        "                else if (shell->table_hover_row == 0 && rely >= 0.0 && rely <= 6.0) kind = 2;\n",
        "                else if (shell->table_hover_row == 0 && rely >= 0.0 && rely <= 0.5) kind = 2;\n",
        "TC-TBL-008",
        "the column drag strip misses a press 2 points below the table top",
    ),
    (
        "drag_threshold_never_reached",
        SHELL,
        "            if (fabs((double)mp.x - shell->table_drag_x0) > 4.0 ||\n                fabs((double)mp.y - shell->table_drag_y0) > 4.0)\n                shell->table_drag_active = 1;\n",
        "            if (fabs((double)mp.x - shell->table_drag_x0) > 4000.0 ||\n                fabs((double)mp.y - shell->table_drag_y0) > 4000.0)\n                shell->table_drag_active = 1;\n",
        "TC-TBL-008",
        "a row drag never passes the movement threshold",
    ),
    (
        "row_drag_target_never_updates",
        SHELL,
        "                    if (kind == 1 && row >= 1) shell->table_drag_target_row = row;\n",
        "                    if (kind == 1 && row >= 1) shell->table_drag_target_row = shell->table_drag_from_row;\n",
        "TC-TBL-008",
        "dragging a row keeps the target on the source row",
    ),
    (
        "col_drag_target_never_updates",
        SHELL,
        "                    else if (kind == 2) shell->table_drag_target_col = col;\n",
        "                    else if (kind == 2) shell->table_drag_target_col = shell->table_drag_from_col;\n",
        "TC-TBL-008",
        "dragging a column keeps the target on the source column",
    ),
    (
        "row_drag_body_index_off",
        SHELL,
        "                        shell->table_op_a = kind == 1 ? from - 1 : from;\n",
        "                        shell->table_op_a = kind == 1 ? from : from;\n",
        "TC-TBL-008",
        "the dragged row index is not converted from data row to body index",
    ),
    (
        "app_move_row_swaps_a_b",
        APP,
        "                changed = yamd_edit_table_move_body_row(&app->doc, start, a, b);\n",
        "                changed = yamd_edit_table_move_body_row(&app->doc, start, b, a);\n",
        "TC-TBL-008",
        "the app moves the target row to the source position instead of the reverse",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
