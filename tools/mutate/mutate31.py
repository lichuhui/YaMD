"""Mutations for the selection highlight painted underneath the glyph ink
(TC-REN-004, TC-WYS-028).

Run from anywhere:  python tools/mutate/mutate31.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

RENDER = "src/core/render.c"
FILES = [RENDER]

MUTATIONS = [
    (
        "fillsafterink",
        RENDER,
        "    if (te > ts) ren_fill_selection(ctx, run, ax, ay, len, ts, te, sel);\n"
        "    pen = ren_draw_glyphs(ctx, run, ax, baseline, size, ink);\n",
        "    pen = ren_draw_glyphs(ctx, run, ax, baseline, size, ink);\n"
        "    if (te > ts) ren_fill_selection(ctx, run, ax, ay, len, ts, te, sel);\n",
        "TC-REN-004",
        "the highlight is filled after the glyphs, covering the selected text",
    ),
    (
        "nofill",
        RENDER,
        "    if (te > ts) ren_fill_selection(ctx, run, ax, ay, len, ts, te, sel);",
        "    if (te > ts && len == 0) ren_fill_selection(ctx, run, ax, ay, len, ts, te, sel);",
        "TC-REN-004",
        "the selection span is never filled",
    ),
    (
        "baroverrun",
        RENDER,
        "            ren_fill(ctx, span_x, ay, pen - span_x, run->h, sel);",
        "            ren_fill(ctx, span_x, ay, pen - span_x + 8.0, run->h, sel);",
        "TC-WYS-028",
        "the highlight bar runs past the selection into unselected text",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
