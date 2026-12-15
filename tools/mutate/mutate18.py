"""Mutations for the accelerators, the click and the wheel's direction
(TC-SHELL-010..014, TC-WYS-024).

Each entry breaks one statement the cases are supposed to protect, rebuilds the
test executable, and expects the named case to go red. A mutation that stays
green means the case does not test what its name says.

Run from anywhere:  python tools/mutate/mutate18.py
"""

from runner import run_suite

SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
DOCVIEW = "src/shell/doc_view.c"
FILES = [SHELL, APP, DOCVIEW]

MUTATIONS = [
    (
        "wheel",
        APP,
        "        const double delta = -(double)ev->dy * 3.0 * line;",
        "        const double delta = (double)ev->dy * 3.0 * line;",
        "TC-SHELL-010",
        "the wheel's sign is inverted: the document goes up when the reader goes down",
    ),
    (
        "nofilter",
        SHELL,
        "    yamd_ui_set_key_filter(ui, shell_wants_key, shell);",
        "",
        "TC-SHELL-013",
        "the canvas takes every key, so CUI never sees an accelerator",
    ),
    (
        "filterall",
        SHELL,
        "        if (k_shortcuts[i].key == (cui_key)ev->raw && k_shortcuts[i].mods == mods) return 0;\n"
        "    }\n"
        "    return 1;",
        "        if (k_shortcuts[i].key == (cui_key)ev->raw && k_shortcuts[i].mods == mods) return 0;\n"
        "    }\n"
        "    return 0;",
        "TC-SHELL-013",
        "every key is handed back to CUI, so the editor never gets one",
    ),
    (
        "noslash",
        SHELL,
        "    { CUI_MOD_PRIMARY, CUI_KEY_SLASH, YAMD_CMD_SOURCE_MODE }",
        "    { CUI_MOD_PRIMARY, CUI_KEY_PERIOD, YAMD_CMD_SOURCE_MODE }",
        "TC-SHELL-013",
        "Ctrl+/ is not an accelerator: the menu label is the only place it exists",
    ),
    (
        "noshortcut",
        SHELL,
        "    } else if (chosen == YAMD_CMD_NONE) {\n"
        "        chosen = take_shortcut(ui);\n"
        "    }",
        "    } else if (chosen == YAMD_CMD_NONE) {\n"
        "        chosen = YAMD_CMD_NONE;\n"
        "    }",
        "TC-SHELL-013",
        "nothing looks for the key: the table is written but never read",
    ),
    (
        "nohit",
        APP,
        "    if (app->shell.click_pending) {\n        app->shell.click_pending = 0;\n        app->doc.caret = app->shell.click_offset;",
        "    if (app->shell.click_pending && app->doc.len == (size_t)-1) {\n        app->shell.click_pending = 0;\n        app->doc.caret = app->shell.click_offset;",
        "TC-SHELL-014",
        "a click is measured and then thrown away: the caret does not move",
    ),
    (
        "hitscroll",
        SHELL,
        "            hit = yamd_doc_view_hit(&shell->view, x, y + yamd_doc_view_scroll_y(&shell->view),\n                                    &offset);",
        "            hit = yamd_doc_view_hit(&shell->view, x, y, &offset);",
        "TC-SHELL-014",
        "the click forgets the scroll offset: a scrolled document places the caret a screen away",
    ),
    (
        "hitmargin",
        DOCVIEW,
        "    local = x - DOC_VIEW_PADDING;",
        "    local = x;",
        "TC-WYS-024",
        "the click forgets the page margin: every caret lands three characters left",
    ),
    (
        "hitmid",
        DOCVIEW,
        "            if (rel < (prev + here) / 2.0) break;",
        "            if (rel > (prev + here) / 2.0) break;",
        "TC-WYS-024",
        "the nearest boundary becomes the farthest one",
    ),
    (
        "hitline",
        DOCVIEW,
        "        d = dy * 1000.0 + dx;",
        "        d = dx;",
        "TC-WYS-024",
        "a line away costs no more than a character away: a click on a wrapped line picks the line above",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
