"""Mutations for the outline collapse/flat view and drag-reorder
(FR-FILE-023, TC-FILE-030)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
FILES = [SHELL, APP]

MUTATIONS = [
    (
        "fold_button_does_not_toggle",
        SHELL,
        "                    outline_set_collapsed(shell, c, i, !collapsed);\n",
        "                    (void)collapsed;\n",
        "TC-FILE-030",
        "pressing the fold control leaves the heading expanded",
    ),
    (
        "collapsed_does_not_hide",
        SHELL,
        "        if (!show_flat && hide_level > 0 && item->level > hide_level) continue;\n",
        "        if (!show_flat && hide_level > 0 && item->level > hide_level && visible == -1)\n"
        "            continue;\n",
        "TC-FILE-030",
        "a folded heading still shows its nested headings",
    ),
    (
        "flat_switch_ignored_by_view",
        SHELL,
        "    show_flat = shell->outline_flat != 0;\n",
        "    show_flat = 0;\n",
        "TC-FILE-030",
        "the Flat switch changes the flag but the tree stays collapsed and indented",
    ),
    (
        "flat_keeps_indentation",
        SHELL,
        "        rowbox.pad_left = show_flat ? 0.0f : (float)(item->level > 1 ? (item->level - 1) * 12 : 0);\n",
        "        rowbox.pad_left = (float)(item->level > 1 ? (item->level - 1) * 12 : 0);\n",
        "TC-FILE-030",
        "flat rows keep their heading-level indentation",
    ),
    (
        "tab_switch_keeps_collapsed",
        SHELL,
        "        shell->outline_tab_id = frame->active_tab_id;\n"
        "        outline_collapse_clear(shell);\n",
        "        shell->outline_tab_id = frame->active_tab_id;\n"
        "        (void)shell;\n",
        "TC-FILE-030",
        "collapsed flags from one tab hide headings in the next",
    ),
    (
        "drag_never_activates",
        SHELL,
        "            shell->outline_drag_from = shell->outline_drag_press;\n"
        "            shell->outline_drag_active = 1;\n",
        "            shell->outline_drag_from = shell->outline_drag_press;\n"
        "            shell->outline_drag_active = 0;\n",
        "TC-FILE-030",
        "dragging past the threshold never picks the heading row up",
    ),
    (
        "drop_ignores_half",
        SHELL,
        "            size_t p = hover_after ? outline_section_end(c, hover_item, len)\n"
        "                                   : c->items[hover_item].start;\n",
        "            size_t p = hover_after ? c->items[hover_item].start\n"
        "                                   : c->items[hover_item].start;\n",
        "TC-FILE-030",
        "dropping on the lower half still inserts before the target",
    ),
    (
        "section_end_ignores_level",
        SHELL,
        "        if (c->items[k].level <= c->items[index].level) return c->items[k].start;\n",
        "        if (c->items[k].level < c->items[index].level) return c->items[k].start;\n",
        "TC-FILE-030",
        "a same-level following heading is not treated as the end of the section",
    ),
    (
        "splice_after_copies_wrong_part",
        APP,
        "        chunks[nch].p = text + end;    chunks[nch].n = at - end;     nch++;\n",
        "        chunks[nch].p = text + start;  chunks[nch].n = at - end;     nch++;\n",
        "TC-FILE-030",
        "moving a section later splices the dragged heading bytes instead of the middle",
    ),
    (
        "app_move_ignores_readonly",
        APP,
        "    if (!app || yamd_doc_readonly(&app->doc)) return 0;\n",
        "    if (!app) return 0;\n",
        "TC-FILE-030",
        "a move request applied to a read-only document edits it",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
