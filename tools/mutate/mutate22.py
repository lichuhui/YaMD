"""Mutations for HOME/END/PageUp/PageDown and the caret parked in the top margin
(TC-SHELL-018, TC-SHELL-019, TC-WYS-026).

Run from anywhere:  python tools/mutate/mutate22.py
"""

from runner import run_suite

APP = "src/shell/app.c"
EDITOR = "src/shell/editor_view.c"
DOCVIEW = "src/shell/doc_view.c"
UICUI = "src/shell/ui_cui.c"
FILES = [APP, EDITOR, DOCVIEW, UICUI]

MUTATIONS = [
    (
        "nomargin",
        EDITOR,
        "    if (view->caret_y < view->padding && view->padding + step <= view->viewport_h)\n"
        "        view->scroll_y += view->caret_y - view->padding;\n"
        "    else if (view->caret_y < 0.0f)",
        "    if (view->caret_y < 0.0f)",
        "TC-SHELL-019",
        "the follow scrolls just far enough: the caret parks on the canvas edge",
    ),
    (
        "edgepark",
        EDITOR,
        "        view->scroll_y += view->caret_y - view->padding;",
        "        view->scroll_y += view->caret_y;",
        "TC-SHELL-019",
        "the margin branch parks the caret at zero instead of a margin down",
    ),
    (
        "endisstart",
        EDITOR,
        "        at = line_content_end(doc, line, count, start);\n    }\n    if (at == doc->caret) return 0;",
        "        at = start;\n    }\n    if (at == doc->caret) return 0;",
        "TC-SHELL-018",
        "END goes to the start of the line",
    ),
    (
        "endbreak",
        EDITOR,
        "        at = line_content_end(doc, line, count, start);\n    }\n    if (at == doc->caret) return 0;",
        "        at = (line < count ? yamd_doc_line_start(doc, line + 1) : doc->len);\n    }\n    if (at == doc->caret) return 0;",
        "TC-SHELL-018",
        "END lands after the line's break, on the next line",
    ),
    (
        "pagestep",
        EDITOR,
        "    lines = (int)floorf(view->viewport_h / step) - 1;",
        "    lines = (int)floorf(view->viewport_h / step);",
        "TC-SHELL-018",
        "a page is the whole screenful: the top line is lost, no overlap",
    ),
    (
        "ctrlignored",
        APP,
        "            if (ev->ctrl) {\n"
        "                size_t want = to_end ? app->doc.len : 0;",
        "            if (ev->ctrl && app->doc.len == (size_t)-1) {\n"
        "                size_t want = to_end ? app->doc.len : 0;",
        "TC-SHELL-018",
        "Ctrl+Home and Ctrl+End are not the document's ends",
    ),
    (
        "nopagemap",
        UICUI,
        "    case CUI_KEY_PAGE_DOWN: return YAMD_UI_KEY_PAGE_DOWN;",
        "    case CUI_KEY_PAGE_DOWN: return YAMD_UI_KEY_OTHER;",
        "TC-SHELL-018",
        "the adapter drops PageDown: the key never reaches the editor",
    ),
    (
        "rendpageminus",
        DOCVIEW,
        "    lines = (int)floor(height / step) - 1;",
        "    lines = (int)floor(height / step);",
        "TC-WYS-026",
        "a page in the rendered view is the whole screenful",
    ),
    (
        "rendendhome",
        DOCVIEW,
        "    if (yamd_doc_view_hit(view, to_end ? 1.0e9 : DOC_VIEW_PADDING, cur + 0.5, &at) != 0) return -1;",
        "    if (yamd_doc_view_hit(view, DOC_VIEW_PADDING, cur + 0.5, &at) != 0) return -1;\n    (void)to_end;",
        "TC-WYS-026",
        "END in the rendered view goes to the left edge like HOME",
    ),
    (
        "rendlineendblock",
        DOCVIEW,
        "    line_top_at(box, 0.0, 0.0, y, &cur, &d, &found);\n    if (!found) cur = y;",
        "    cur = yamd_lazy_block_top(view->lazy, index);\n    (void)d; (void)found;",
        "TC-WYS-026",
        "HOME/END use the block's top line, not the caret's own displayed line",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
