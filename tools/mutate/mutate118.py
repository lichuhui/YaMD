"""Mutations for round 140: table hover controls anchored to the view's table
geometry and refreshed across scroll/edit (TC-TBL-013) - viewport stamp,
table block/start validation, refreshed document rectangle, and the one-frame
pending hold while an edit rebuilds the lazy index."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

SHELL = "src/shell/shell.c"
DOCVIEW = "src/shell/doc_view.c"
FILES = [SHELL, DOCVIEW]
CT = "TC-TBL-013"

MUTATIONS = [
    # ---- the cached hover box only belongs to the viewport it was hit in ----
    ('hover_scroll_stamp_ignored', SHELL,
     '           shell->table_hover_scroll == yamd_doc_view_scroll_y(v) &&',
     '           shell->table_hover_scroll == shell->table_hover_scroll &&',
     CT, 'bridge keeps the cards after the view scrolled under a still pointer'),
    ('hover_refresh_skipped', SHELL,
     '        if (fresh != 0 && table_hover_bridge(shell, (double)mp.x, (double)mp.y)) {',
     '        if (table_hover_bridge(shell, (double)mp.x, (double)mp.y)) {',
     CT, 'deleted table is not validated before the bridge keeps the controls'),
    ('hover_refresh_never', SHELL,
     '        int fresh = table_hover_refresh_rect(shell);',
     '        int fresh = 1;',
     CT, 'remembered rectangle is never re-read or validated'),
    ('hover_rect_not_updated', SHELL,
     '''    shell->table_hover_x = (double)shell->canvas_x + l;
    shell->table_hover_y = (double)shell->canvas_y + t;
    shell->table_hover_w = w;
    shell->table_hover_h = h;
    return 1;''',
     '''    (void)l;
    (void)t;
    (void)w;
    (void)h;
    return 1;''',
     CT, 'refreshed table rectangle is discarded (height/position stay stale)'),
    ('hover_pending_dropped', SHELL,
     '    if (!v->lazy || !v->have_index) return 2;',
     '    if (!v->lazy || !v->have_index) return 0;',
     CT, 'frame between edit and re-index drops the hover instead of holding it'),
    ('heads_pending_hold_off', SHELL,
     '    int hold = shell->table_hover_pending;',
     '    int hold = 0;',
     CT, 'pending frame rebuilds cards without their stored geometry'),
    ('heads_pending_col_fallback_off', SHELL,
     '    int old_col_shown = shell->table_column_head_shown;',
     '    int old_col_shown = 0;',
     CT, 'column card disappears on the pending frame, moving the toolbar off the pointer'),

    # ---- document-space table rectangle (table-must-be-a-table, scroll) ----
    ('table_rect_role_unchecked', DOCVIEW,
     '''    box = yamd_lazy_block_box(view->lazy, index);
    if (!box || box->role != YAMD_BOX_ROLE_TABLE) return 0;
    if (left) *left = DOC_VIEW_PADDING + box->x;''',
     '''    box = yamd_lazy_block_box(view->lazy, index);
    if (!box) return 0;
    if (left) *left = DOC_VIEW_PADDING + box->x;''',
     CT, 'a paragraph replacing the table is accepted as the hovered table'),
    ('table_rect_top_unscrolled', DOCVIEW,
     '    if (top) *top = yamd_lazy_block_top(view->lazy, index) - view->scroll_y;',
     '    if (top) *top = yamd_lazy_block_top(view->lazy, index);',
     CT, 'refreshed table top ignores the current scroll offset'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
