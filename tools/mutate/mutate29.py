"""Mutations for the strikethrough and link commands and the decoration rules
(TC-WYS-034, TC-REN-003).

Run from anywhere:  python tools/mutate/mutate29.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FORMAT = "src/core/format.c"
RENDER = "src/core/render.c"
SHELL = "src/shell/shell.c"
FILES = [FORMAT, RENDER, SHELL]

MUTATIONS = [
    (
        "striketick",
        FORMAT,
        "    } else if (kind == YAMD_FORMAT_STRIKE) {\n"
        "        open = \"~~\";\n"
        "        close = \"~~\";\n"
        "        open_len = close_len = 2;\n",
        "    } else if (kind == YAMD_FORMAT_STRIKE) {\n"
        "        open = \"~\";\n"
        "        close = \"~\";\n"
        "        open_len = close_len = 1;\n",
        "TC-WYS-034",
        "strikethrough wraps with one tilde",
    ),
    (
        "strikeempty",
        FORMAT,
        "    size_t want = (kind == YAMD_FORMAT_BOLD || kind == YAMD_FORMAT_STRIKE) ? 2 : 1;",
        "    size_t want = (kind == YAMD_FORMAT_BOLD) ? 2 : 1;",
        "TC-WYS-034",
        "an empty strike pair is read as one tilde and cannot be removed",
    ),
    (
        "striketype",
        FORMAT,
        "    case YAMD_FORMAT_STRIKE: type = YAMD_MD_DEL; break;",
        "    case YAMD_FORMAT_STRIKE: type = YAMD_MD_EMPH; break;",
        "TC-WYS-034",
        "strike looks for an emphasis node instead of a deletion node",
    ),
    (
        "altshortcutmods",
        SHELL,
        "    mods = (ev->ctrl ? CUI_MOD_CTRL : 0) | (ev->shift ? CUI_MOD_SHIFT : 0) |\n"
        "           (ev->alt ? CUI_MOD_ALT : 0) | (ev->super ? CUI_MOD_SUPER : 0);",
        "    mods = (ev->ctrl ? CUI_MOD_CTRL : 0) | (ev->shift ? CUI_MOD_SHIFT : 0) |\n"
        "           (ev->super ? CUI_MOD_SUPER : 0);",
        "TC-WYS-034",
        "Alt is dropped from the captured modifier mask: Alt+Shift+5 never matches",
    ),
    (
        "linkcaret",
        FORMAT,
        "            doc->caret = doc->anchor = b + 3;",
        "            doc->caret = doc->anchor = b + 1;",
        "TC-WYS-034",
        "after wrapping a link the caret lands after ] instead of inside ()",
    ),
    (
        "linkclose",
        FORMAT,
        "        if (yamd_doc_replace(doc, b, b, \"]()\", 3) &&",
        "        if (yamd_doc_replace(doc, b, b, \"]( )\", 4) &&",
        "TC-WYS-034",
        "the link tail has a space between the parentheses",
    ),
    (
        "linklabel",
        FORMAT,
        "        label_end = node->last_child->end;",
        "        label_end = node->start + 1;",
        "TC-WYS-034",
        "the address of an existing link is looked for after the opening bracket",
    ),
    (
        "linkcollapsed",
        FORMAT,
        "            doc->caret = doc->anchor = a + 1; /* between the brackets */",
        "            doc->caret = doc->anchor = a; /* between the brackets */",
        "TC-WYS-034",
        "a collapsed link leaves the caret before the brackets",
    ),
    (
        "strikelineoff",
        RENDER,
        "        if (run->style & YAMD_FONT_STRIKE)\n"
        "            ren_fill(ctx, ax, baseline - size * REN_STRIKE_OFFSET, w, REN_LINE, ink);",
        "        if ((run->style & YAMD_FONT_STRIKE) && size < 0.0)\n"
        "            ren_fill(ctx, ax, baseline - size * REN_STRIKE_OFFSET, w, REN_LINE, ink);",
        "TC-REN-003",
        "no strikethrough rule is drawn",
    ),
    (
        "linklineoff",
        RENDER,
        "        if (run->style & YAMD_FONT_LINK)\n"
        "            ren_fill(ctx, ax, baseline + REN_UNDERLINE_OFFSET, w, REN_LINE, ink);",
        "        if ((run->style & YAMD_FONT_LINK) && size < 0.0)\n"
        "            ren_fill(ctx, ax, baseline + REN_UNDERLINE_OFFSET, w, REN_LINE, ink);",
        "TC-REN-003",
        "no link underline is drawn",
    ),
    (
        "strikemisplaced",
        RENDER,
        "            ren_fill(ctx, ax, baseline - size * REN_STRIKE_OFFSET, w, REN_LINE, ink);",
        "            ren_fill(ctx, ax, baseline + size * REN_STRIKE_OFFSET, w, REN_LINE, ink);",
        "TC-REN-003",
        "the strike rule is drawn below the baseline",
    ),
    (
        "linkmisplaced",
        RENDER,
        "            ren_fill(ctx, ax, baseline + REN_UNDERLINE_OFFSET, w, REN_LINE, ink);",
        "            ren_fill(ctx, ax, baseline - size * 1.0, w, REN_LINE, ink);",
        "TC-REN-003",
        "the link rule is drawn at the top of the em instead of below the baseline",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
