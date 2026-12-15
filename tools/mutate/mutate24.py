"""Mutations for selection, table keys, synthetic bold/italic, marker expansion
and HOME's two steps (TC-TXT-M1-SELECT, TC-SHELL-021/022/023, TC-WYS-026/028/029,
TC-REN-002).

Run from anywhere:  python tools/mutate/mutate24.py
"""

from runner import run_suite

APP = "src/shell/app.c"
EDITOR = "src/shell/editor_view.c"
DOCVIEW = "src/shell/doc_view.c"
SHELL = "src/shell/shell.c"
RENDER = "src/core/render.c"
CANVAS = "src/core/canvas.c"
LAYOUT = "src/core/layout.c"
THEME = "src/core/theme.c"
DOC = "src/core/doc.c"
FILES = [APP, EDITOR, DOCVIEW, SHELL, RENDER, CANVAS, LAYOUT, THEME, DOC]

MUTATIONS = [
    (
        "selcollapse",
        APP,
        "            if (extend) app->doc.anchor = anchor;",
        "            if (extend) { app->doc.anchor = app->doc.caret; (void)anchor; }",
        "TC-SHELL-021",
        "Shift+arrow collapses the anchor instead of extending",
    ),
    (
        "nobar",
        EDITOR,
        "    if (!yamd_doc_selection(doc, &a, &b)) return;",
        "    if (!yamd_doc_selection(doc, &a, &b) || 1) return;",
        "TC-SHELL-021",
        "the source view draws no selection bar",
    ),
    (
        "noselrender",
        RENDER,
        "        *ts = a;\n        *te = b;\n        return;",
        "        *ts = a * 0;\n        *te = b * 0;\n        return;",
        "TC-WYS-028",
        "the rendered view fills no selection span",
    ),
    (
        "nopick",
        RENDER,
        "        picked = te > ts && at < te && next > ts;",
        "        picked = 0;",
        "TC-WYS-028",
        "no glyph is picked for the highlight",
    ),
    (
        "nodbl",
        SHELL,
        "                dbl = shell->have_click && now - shell->last_click_time <= 0.5 &&",
        "                dbl = 0 && shell->have_click && now - shell->last_click_time <= 0.5 &&",
        "TC-SHELL-022",
        "a double click is never a word",
    ),
    (
        "nodrag",
        SHELL,
        "            if (shell->press_moved) {\n"
        "                shell->click_offset = offset;\n"
        "                shell->click_pending = 1;\n"
        "                shell->click_set_anchor = 0;\n"
        "            }",
        "            if (shell->press_moved && shell->press_moved < 0) {\n"
        "                shell->click_offset = offset;\n"
        "                shell->click_pending = 1;\n"
        "                shell->click_set_anchor = 0;\n"
        "            }",
        "TC-SHELL-022",
        "dragging does not move the caret",
    ),
    (
        "wordascii",
        DOC,
        "    return 1;\n}\n\nint yamd_doc_word_at",
        "    return 3;\n}\n\nint yamd_doc_word_at",
        "TC-TXT-M1-SELECT",
        "a non-ASCII code point is not a word character: a Chinese phrase is punctuation",
    ),
    (
        "extenddir",
        DOC,
        "        doc->caret = yamd_grapheme_prev(text, doc->len, doc->caret);\n    } else {\n        if (doc->caret >= doc->len) return;",
        "        doc->caret = yamd_grapheme_next(text, doc->len, doc->caret);\n    } else {\n        if (doc->caret >= doc->len) return;",
        "TC-TXT-M1-SELECT",
        "extend left moves right",
    ),
    (
        "homestep",
        EDITOR,
        "        at = (doc->caret == nb && nb != start) ? start : nb;",
        "        at = nb;",
        "TC-SHELL-021",
        "HOME never reaches the margin of an indented line",
    ),
    (
        "tabledelim",
        DOCVIEW,
        "        if (line != 1) {",
        "        if (1) {",
        "TC-SHELL-023",
        "the delimiter row is a row of cells for Tab",
    ),
    (
        "tabcols",
        APP,
        "    cols = (int)pipes + (lead && trail ? -1 : 1);",
        "    cols = 1;",
        "TC-SHELL-023",
        "the added row is one cell wide",
    ),
    (
        "wrapbound",
        DOCVIEW,
        "    const yamd_box *hit = caret_find_run_walk(box, ox, oy, offset, 1, out_x, out_y, out_h);\n"
        "    if (hit) return hit;\n"
        "    return caret_find_run_walk(box, ox, oy, offset, 0, out_x, out_y, out_h);",
        "    const yamd_box *hit = caret_find_run_walk(box, ox, oy, offset, 0, out_x, out_y, out_h);\n"
        "    if (hit) return hit;\n"
        "    return caret_find_run_walk(box, ox, oy, offset, 1, out_x, out_y, out_h);",
        "TC-SHELL-023",
        "a byte at a wrap belongs to the line that ends there: Down stands still",
    ),
    (
        "nobold",
        RENDER,
        "                double bold = (run->style & YAMD_FONT_BOLD) ? REN_BOLD_STROKE * size * ctx->scale : 0.0;",
        "                double bold = 0.0;",
        "TC-REN-002",
        "bold is drawn like regular",
    ),
    (
        "noitalic",
        RENDER,
        "                double shear = (run->style & YAMD_FONT_ITALIC) ? REN_ITALIC_SHEAR : 0.0;",
        "                double shear = 0.0;",
        "TC-REN-002",
        "italic is drawn upright",
    ),
    (
        "shearoff",
        CANVAS,
        "    if (shear == 0.0) {",
        "    if (1) {",
        "TC-REN-002",
        "the sheared composite ignores the shear",
    ),
    (
        "noexpand",
        LAYOUT,
        "            } else if (options->expand_show && a->node && a->end > a->start &&",
        "            } else if (options->expand_show && options->expand_show < 0 && a->node && a->end > a->start &&",
        "TC-WYS-029",
        "markers are never shown",
    ),
    (
        "expandall",
        LAYOUT,
        "                       options->expand_caret >= a->node->start &&\n"
        "                       options->expand_caret <= a->node->end) {",
        "                       options->expand_caret >= 0) {",
        "TC-WYS-029",
        "every marker in the block is shown, wherever the caret is",
    ),
    (
        "nobreakfilter",
        LAYOUT,
        "                       !lay_mark_is_break(src, src_len, a) &&\n",
        "",
        "TC-WYS-026",
        "a paragraph's own trailing newline is shown as a marker",
    ),
    (
        "nomuted",
        THEME,
        "    if (box && (box->style & YAMD_FONT_MARK)) return theme->token[YAMD_THEME_TEXT_MUTED];\n",
        "",
        "TC-WYS-029",
        "a shown marker is drawn in the body ink",
    ),
    (
        "noleftmark",
        DOCVIEW,
        "    if (dir < 0) {\n        yamd_lazy_visible_range(view->lazy, &first, &last);\n"
        "        for (i = first; i < last; i++) {\n"
        "            const yamd_box *b = yamd_lazy_block_box(view->lazy, i);\n"
        "            const yamd_box *run;",
        "    if (0) {\n        yamd_lazy_visible_range(view->lazy, &first, &last);\n"
        "        for (i = first; i < last; i++) {\n"
        "            const yamd_box *b = yamd_lazy_block_box(view->lazy, i);\n"
        "            const yamd_box *run;",
        "TC-WYS-029",
        "left at the start of a run skips the shown marker in front of it",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
