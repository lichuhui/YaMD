"""Mutations for round 137: table hover controls kept across the gaps
(TC-TBL-012) and restyled as floating cards with ghost icon/text buttons."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

SHELL = "src/shell/shell.c"
FILES = [SHELL]
C12 = "TC-TBL-012"
C9 = "TC-TBL-009"

MUTATIONS = [
    # ---- hover bridge box (keeps controls while pointer travels to them) ----
    ('bridge_disabled', SHELL,
     '    if (shell->table_hover_valid && table_hover_bridge(shell, (double)mp.x, (double)mp.y))\n        return;',
     '    if (shell->table_hover_valid && shell->frames_built < 0 &&\n        table_hover_bridge(shell, (double)mp.x, (double)mp.y))\n        return;',
     C12, 'bridge never retains hover across the gaps'),
    ('bridge_no_toolbar', SHELL,
     '    if (shell->table_toolbar_shown) {',
     '    if (shell->table_toolbar_shown && shell->frames_built < 0) {',
     C12, 'bridge box leaves out the toolbar card'),
    ('bridge_no_row_head', SHELL,
     '    if (shell->table_row_head_shown) {',
     '    if (shell->table_row_head_shown && shell->frames_built < 0) {',
     C12, 'bridge box leaves out the row head card'),
    ('bridge_toolbar_height_cut', SHELL,
     '            y1 = shell->table_toolbar_y + shell->table_toolbar_h;',
     '            y1 = shell->table_toolbar_y + 1.0;',
     C12, 'bridge box stops just inside the toolbar so its lower buttons lose hover'),
    ('hover_clear_removed', SHELL,
     '    if (shell->table_hover_valid && table_hover_bridge(shell, (double)mp.x, (double)mp.y))\n        return;\n    shell->table_hover_valid = 0;\n}',
     '    if (shell->table_hover_valid && table_hover_bridge(shell, (double)mp.x, (double)mp.y))\n        return;\n    (void)shell;\n}',
     C12, 'leaving the table and cards no longer hides them'),
    ('hover_skips_cells_in_bridge', SHELL,
     '            if (yamd_doc_view_table_hit(&shell->view, lx, doc_y, &bi, &row, &col, &left, &top,\n                                         &w, &h) &&\n                yamd_doc_view_block_range(&shell->view, bi, &bs, &be) == 0) {',
     '            if (!(shell->table_hover_valid &&\n                  table_hover_bridge(shell, (double)mp.x, (double)mp.y)) &&\n                yamd_doc_view_table_hit(&shell->view, lx, doc_y, &bi, &row, &col, &left, &top,\n                                         &w, &h) &&\n                yamd_doc_view_block_range(&shell->view, bi, &bs, &be) == 0) {',
     C9, 'moving across cells keeps the old target instead of updating it'),

    # ---- row/column head cards ----
    ('head_btn_22', SHELL,
     '#define TABLE_HEAD_BTN 20.0    /* square add/delete button, logical points */',
     '#define TABLE_HEAD_BTN 22.0    /* square add/delete button, logical points */',
     C12, 'head buttons grow past the 20pt logical size'),
    ('head_pad_3', SHELL,
     '#define TABLE_HEAD_PAD 1.0',
     '#define TABLE_HEAD_PAD 3.0',
     C12, 'head card padding pushes the row card over the table edge'),
    ('head_button_height_30', SHELL,
     '    cb->height = CUI_PX(TABLE_HEAD_BTN);',
     '    cb->height = CUI_PX(30.0);',
     C12, 'head buttons become tall capsules instead of squares'),
    ('head_delete_solid_danger', SHELL,
     '    if (danger) cb->color = CUI_COLOR_DANGER;',
     '    if (danger) cb->variant = CUI_BUTTON_DANGER;',
     C12, 'delete head button returns to a solid red fill'),
    ('head_delete_no_red', SHELL,
     '    if (danger) cb->color = CUI_COLOR_DANGER;',
     '    (void)danger;',
     C12, 'delete head button loses its red icon colour'),
    ('row_head_width_reported', SHELL,
     '        shell->table_row_head_w = cw;',
     '        shell->table_row_head_w = TABLE_HEAD_BTN;',
     C12, 'reported row card rectangle is narrower than its buttons'),
    ('col_head_height_reported', SHELL,
     '        shell->table_column_head_h = ch;',
     '        shell->table_column_head_h = 0.0;',
     C12, 'reported column card rectangle has no height'),

    # ---- toolbar card and buttons ----
    ('toolbar_button_secondary', SHELL,
     '    cb.variant = CUI_BUTTON_GHOST;\n    cb.tooltip = tooltip;\n    if (danger) cb.color = CUI_COLOR_DANGER;',
     '    cb.variant = CUI_BUTTON_SECONDARY;\n    cb.tooltip = tooltip;\n    if (danger) cb.color = CUI_COLOR_DANGER;',
     C12, 'toolbar buttons fill with grey chip backgrounds instead of ghost'),
    ('toolbar_button_height_30', SHELL,
     '    cb.height = CUI_PX(TABLE_TOOLBAR_BTN_H);',
     '    cb.height = CUI_PX(30.0);',
     C12, 'toolbar buttons spill past the card vertically'),
    ('toolbar_h_26', SHELL,
     '#define TABLE_TOOLBAR_H 30.0',
     '#define TABLE_TOOLBAR_H 26.0',
     C12, 'toolbar card is shorter than its buttons plus padding'),
    ('toolbar_w_800', SHELL,
     '#define TABLE_TOOLBAR_W 640.0  /* fits the eight labelled actions and separators */',
     '#define TABLE_TOOLBAR_W 800.0  /* fits the eight labelled actions and separators */',
     C12, 'toolbar card stretches to the table width instead of hugging content'),
    ('toolbar_width_table', SHELL,
     '    w = TABLE_TOOLBAR_W;',
     '    w = shell->table_hover_w;',
     C12, 'toolbar width copies the table width'),
    ('toolbar_delete_solid_danger', SHELL,
     '    if (danger) cb.color = CUI_COLOR_DANGER;',
     '    if (danger) cb.variant = CUI_BUTTON_DANGER;',
     C12, 'toolbar delete actions return to solid red blocks'),
    ('toolbar_delete_no_red', SHELL,
     '    if (danger) cb.color = CUI_COLOR_DANGER;',
     '    (void)danger;',
     C12, 'toolbar delete actions lose their red label colour'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
