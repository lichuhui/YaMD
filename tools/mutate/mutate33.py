"""Mutations for the centred HTML wrapper and the offline image label
(TC-LAY-015, TC-REN-005, TC-VIEW-003).

Run from anywhere:  python tools/mutate/mutate33.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

LAYOUT = "src/core/layout.c"
LAZY = "src/core/lazy.c"
RENDER = "src/core/render.c"
VIEW = "src/shell/doc_view.c"
FILES = [LAYOUT, LAZY, RENDER, VIEW]

MUTATIONS = [
    (
        "nocentertag",
        LAYOUT,
        "    return center ? 1 : 0;",
        "    return 0;",
        "TC-LAY-015",
        "the centre wrapper tag is not recognised, so nothing is centred",
    ),
    (
        "nocentershift",
        LAYOUT,
        "            line->x = line->w < width ? (width - line->w) / 2.0 : 0.0;",
        "            line->x = line->w < width ? (width - line->w) : 0.0;",
        "TC-LAY-015",
        "centred lines are right-aligned instead of centred",
    ),
    (
        "nolazytag",
        LAYOUT,
        "        if (center > 0) yamd_layout_center_box(block, width);",
        "        (void)center;",
        "TC-LAY-015",
        "the whole-document layout never centres a block",
    ),
    (
        "lazycenterflag",
        LAZY,
        "                doc->center[i] = center_depth > 0;",
        "                doc->center[i] = 0;",
        "TC-VIEW-003",
        "the lazy index drops the centre flag so the view draws left-aligned",
    ),
    (
        "lazytagheight",
        LAZY,
        "                if (tag > 0) {\n"
        "                    center_depth++;\n"
        "                    doc->advance[i] = 0.0;\n"
        "                    doc->measured[i] = 1;\n"
        "                    continue;\n"
        "                }",
        "                if (tag > 0) {\n"
        "                    center_depth++;\n"
        "                    doc->advance[i] = lazy_estimate_span(doc, start, end);\n"
        "                    doc->measured[i] = 1;\n"
        "                    continue;\n"
        "                }",
        "TC-LAY-015",
        "the opening centre tag keeps its estimated height and pushes the heading down",
    ),
    (
        "nolabel",
        LAYOUT,
        "    if (!options->image_label_fallback || !src) return 1;",
        "    if (!options->image_label_fallback || !src || options->width > 0.0) return 1;",
        "TC-LAY-015",
        "no alt text label is created for an image without a size",
    ),
    (
        "noaltcopy",
        LAYOUT,
        "            if (items[i].label && items[i].label_len) {",
        "            if (items[i].label && items[i].label_len == 0) {",
        "TC-LAY-015",
        "the image box loses its alt text",
    ),
    (
        "nopill",
        RENDER,
        "        if (box->alt && box->alt[0]) {",
        "        if (box->alt && box->alt[0] && box->size < 0.0) {",
        "TC-REN-005",
        "a pixel-less image draws no alt-text pill",
    ),
    (
        "noviewflag",
        VIEW,
        "    view->layout.image_label_fallback = 1;",
        "    view->layout.image_label_fallback = 0;",
        "TC-VIEW-003",
        "the reading view keeps the fallback off and hides every remote image",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
