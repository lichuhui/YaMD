"""Mutations for the rendered editing view (TC-WYS-020/021/022/023).

Each entry breaks one statement the cases are supposed to protect, rebuilds the
test executable, and expects the named case to go red. A mutation that stays
green means the case does not test what its name says.

Run from anywhere:  python tools/mutate/mutate17.py
"""

from runner import run_suite

LAYOUT = "src/core/layout.c"
DOCVIEW = "src/shell/doc_view.c"
FILE = "src/service/file.c"
FILES = [LAYOUT, DOCVIEW, FILE]

MUTATIONS = [
    (
        "split",
        LAYOUT,
        "        while (j < to && items[j].style == style && !items[j].image && !items[j].barrier) {",
        "        while (j < to && items[j].style == style && !items[j].image) {",
        "TC-WYS-020",
        "a run swallows the seam: its range spans bytes it did not turn into text",
    ),
    (
        "html",
        LAYOUT,
        "            if (a->node && a->node->type == YAMD_MD_HTML_INLINE) {\n"
        "                if (!lay_push_barrier(out, a, 0.0)) out->failed = 1;\n"
        "                break;\n"
        "            }\n",
        "            if (a->node && a->node->type == YAMD_MD_HTML_INLINE) break;\n",
        "TC-WYS-020",
        "inline HTML leaves a gap inside the run instead of splitting it",
    ),
    (
        "widget",
        LAYOUT,
        "            } else if (!lay_push_barrier(out, a, 0.0)) {\n"
        "                out->failed = 1;\n"
        "            }\n",
        "            }\n",
        "TC-WYS-020",
        "an object that draws nothing leaves its bytes inside the run",
    ),
    (
        "runlen",
        LAYOUT,
        "                src_end = items[k].end;",
        "                src_end = src_start + bytes + items[k].len;",
        "TC-WYS-020b",
        "the run's range is counted in text bytes: a folded escape shortens it",
    ),
    (
        "nofence",
        LAYOUT,
        "                             content + start, ctx->options);",
        "                             content - content, ctx->options);",
        "TC-WYS-020b",
        "the code column's bytes are not recorded: no caret can sit in a code block",
    ),
    (
        "carety",
        DOCVIEW,
        "    if (y) *y = ry;",
        "    if (y) *y = yamd_lazy_block_top(view->lazy, index) + ry;",
        "TC-WYS-022",
        "the block's top is added to a box that already carries it",
    ),
    (
        "caretx",
        DOCVIEW,
        "    if (x) *x = DOC_VIEW_PADDING + rx + advance;",
        "    if (x) *x = rx + advance;",
        "TC-WYS-021",
        "the caret is drawn in the page margin, left of the text",
    ),
    (
        "snap",
        DOCVIEW,
        "        if (!*best || d < *distance) {",
        "        if (!*best || d > *distance) {",
        "TC-WYS-021",
        "an offset inside a marker has nowhere to go instead of snapping to its edge",
    ),
    (
        "lastblock",
        DOCVIEW,
        "    if (!view || !view->lazy || !view->md) return -1;\n    index = yamd_doc_view_block_at(view, offset);",
        "    if (!view || !view->lazy || !view->md) return -1;\n    index = view->blocks > 0 ? view->blocks - 1 : -1;",
        "TC-WYS-023",
        "every caret lands in the last block",
    ),
    (
        "follow",
        DOCVIEW,
        "    if (view->have_followed && view->followed_caret == view->caret) return 0;",
        "    if (0) return 0;",
        "TC-WYS-022",
        "the view follows the caret every frame: a wheel notch is undone at once",
    ),
    (
        "openend",
        FILE,
        "    doc->caret = 0;\n    doc->anchor = 0;",
        "    doc->caret = doc->len;\n    doc->anchor = doc->len;",
        "TC-LAY-013",
        "opening a document puts the caret - and the view - at its end",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
