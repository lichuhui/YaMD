"""Mutations for the display model (TC-WYS-012/012b/012c).

Each entry breaks one statement the model cases are supposed to protect,
rebuilds the test executable, and expects the named case to go red. A mutation
that stays green means the case does not test what its name says.

Run from anywhere:  python tools/mutate/mutate16.py
"""

from runner import run_suite

MODEL = "src/core/model.c"
FILES = [MODEL]

MUTATIONS = [
    (
        "seamhead",
        MODEL,
        "        if (child->start > cursor) {\n"
        "            if (model_emit_seam(src, src_len, cursor, child->start, node, out)) return -1;\n"
        "        }\n",
        "",
        "TC-WYS-012b",
        "the markers before a child are never emitted: every `**` in the document leaves a hole",
    ),
    (
        "seamtail",
        MODEL,
        "    if (cursor < node->end) {\n"
        "        if (model_emit_seam(src, src_len, cursor, node->end, node, out)) return -1;\n"
        "    }\n",
        "",
        "TC-WYS-012b",
        "the markers after the last child are never emitted: a paragraph's closing newline",
    ),
    (
        "tick",
        MODEL,
        "        if (ticks > 0 && node->end - node->start >= ticks * 2 && src) {",
        "        if (ticks > 0 && node->end - node->start >= ticks * 2 + 100 && src) {",
        "TC-WYS-012",
        "a code span is never split: its backticks are swallowed by the text atom",
    ),
    (
        "task",
        MODEL,
        "    if (owner->type == YAMD_MD_ITEM && owner->task && end > start + 2 && src) {",
        "    if (owner->type == YAMD_MD_ITEM && owner->task > 2 && end > start + 2 && src) {",
        "TC-WYS-012",
        "a checkbox stays part of the marker seam: nothing the reader can click",
    ),
    (
        "image",
        MODEL,
        "    case YAMD_MD_IMAGE:\n    case YAMD_MD_MATH_INLINE:",
        "    case YAMD_MD_MATH_INLINE:",
        "TC-WYS-012",
        "a picture is walked as a container: its alt text becomes a text atom",
    ),
    (
        "style",
        MODEL,
        "    case YAMD_MD_STRONG: return style | YAMD_FONT_BOLD;",
        "    case YAMD_MD_STRONG: return style;",
        "TC-WYS-012",
        "inline style is not inherited: bold text laid out regular",
    ),
    (
        "softbreak",
        MODEL,
        '        return atom_push(out, YAMD_ATOM_MARK, node->start, node->end, " ", 1, style, node);',
        "        return atom_push(out, YAMD_ATOM_MARK, node->start, node->end, NULL, 0, style, node);",
        "TC-WYS-012",
        "a soft break draws nothing instead of a space",
    ),
    (
        "covergap",
        MODEL,
        "        if (a->start > cursor) {\n"
        "            /* A hole: the bytes between cursor and a->start have no atom. */\n"
        "            if (out) {\n"
        "                out->at = cursor;\n"
        "                out->overlap = 0;\n"
        "            }\n"
        "            return 1;\n"
        "        }\n",
        "",
        "TC-WYS-012c",
        "the cover check stops seeing holes: every I3 assertion becomes decorative",
    ),
    (
        "coverlap",
        MODEL,
        "        if (a->start < cursor) {\n"
        "            /* Two atoms claim the same bytes - the one behind starts before the\n"
        "             * cover reached it. */\n"
        "            if (out) {\n"
        "                out->at = a->start;\n"
        "                out->overlap = 1;\n"
        "            }\n"
        "            return 1;\n"
        "        }\n",
        "",
        "TC-WYS-012c",
        "the cover check stops seeing overlap",
    ),
    (
        "covertail",
        MODEL,
        "    if (cursor != end) {",
        "    if (cursor < end) {",
        "TC-WYS-012c",
        "an atom running past the end of its block is not reported",
    ),
    (
        "coverempty",
        MODEL,
        "    if (cursor != end) {",
        "    if (cursor != end && atoms->count) {",
        "TC-WYS-012c",
        "a block with bytes and no atoms is reported as covered",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
