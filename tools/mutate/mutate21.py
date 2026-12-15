"""Mutations for table editing and the caret's step over hidden markers
(TC-SHELL-017).

Run from anywhere:  python tools/mutate/mutate21.py
"""

from runner import run_suite

APP = "src/shell/app.c"
DOCVIEW = "src/shell/doc_view.c"
MDBLOCK = "src/core/md_block.c"
FILES = [APP, DOCVIEW, MDBLOCK]

MUTATIONS = [
    (
        "notable",
        MDBLOCK,
        "    else if (node->type == YAMD_MD_TABLE) md_walk_table_inlines(&parser, node);",
        "",
        "TC-SHELL-017",
        "a table asked for on its own never parses its cells: every cell is empty",
    ),
    (
        "stepbyte",
        APP,
        "        } else if (app->shell.render &&\n"
        "                   (ev->key == YAMD_UI_KEY_LEFT || ev->key == YAMD_UI_KEY_RIGHT)) {",
        "        } else if (app->shell.render &&\n"
        "                   (ev->key == YAMD_UI_KEY_LEFT && ev->key == YAMD_UI_KEY_RIGHT)) {",
        "TC-SHELL-017",
        "left and right walk the source bytes: four presses for four invisible bytes",
    ),
    (
        "stepdir",
        DOCVIEW,
        "                    if (dir > 0 ? next > at : next < at) {",
        "                    if (dir > 0 ? next < at : next > at) {",
        "TC-SHELL-017",
        "the step inside a run goes the wrong way",
    ),
    (
        "stepfar",
        DOCVIEW,
        "            if (!*found || (dir > 0 ? at < *best : at > *best)) {",
        "            if (!*found || (dir > 0 ? at > *best : at < *best)) {",
        "TC-SHELL-017",
        "the farthest run edge wins instead of the nearest",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
