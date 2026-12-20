"""Mutations for round 146: the system caption is replaced by cui_title_bar,
with the menu bar and window buttons in one row (TC-SHELL-026)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

SHELL = "src/shell/shell.c"
WINDOW = "tests/fixtures/window.c"
FILES = [SHELL, WINDOW]
CASE = "TC-SHELL-026"

MUTATIONS = [
    ('no_titlebar', SHELL,
     '''    cui_title_bar_begin(ctx, "titlebar", NULL);
    chosen = build_menu_bar(shell, ui, frame->doc);
    cui_title_bar_end(ctx);''',
     '''    chosen = build_menu_bar(shell, ui, frame->doc);''',
     CASE, 'the menu bar is not wrapped in a title bar row'),
    ('menubar_outside', SHELL,
     '''    cui_title_bar_begin(ctx, "titlebar", NULL);
    chosen = build_menu_bar(shell, ui, frame->doc);
    cui_title_bar_end(ctx);''',
     '''    chosen = build_menu_bar(shell, ui, frame->doc);
    cui_title_bar_begin(ctx, "titlebar", NULL);
    cui_title_bar_end(ctx);''',
     CASE, 'the title bar row is separate from and below the menu bar'),
    ('fixture_native_caption', WINDOW,
     '    desc.custom_title_bar = true;',
     '    desc.custom_title_bar = false;',
     CASE, 'the real window keeps the system caption'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
