"""Mutations for round 138: Preferences dialog fit and scrollable page body
(TC-PREF-004) — CUI always-visible scrollbar, dialog width/tabs fit, body
height budget/measurement/compact pages, gutter padding and page-change reset."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

WIDGETS = "third_party/cui/src/cui_widgets.c"
SHELL = "src/shell/shell.c"
FILES = [WIDGETS, SHELL]
C4 = "TC-PREF-004"

MUTATIONS = [
    # ---- CUI scroll: always-visible bar option (YaMD local patch) ----
    ('cui_bar_never_forced', WIDGETS,
     '    bool show = recent || st->hover_bar || st->drag_y || (st->always_bar && max_y > 0.5f);',
     '    bool show = recent || st->hover_bar || st->drag_y;',
     C4, 'overflowing preferences page shows no scrollbar at rest'),
    ('cui_bar_option_not_stored', WIDGETS,
     '    st->always_bar = o->always_bar;',
     '    st->always_bar = false;',
     C4, 'scroll begin ignores the always-bar option'),

    # ---- dialog width / header tabs ----
    ('pref_width_640', SHELL,
     '    opts.width = 720;',
     '    opts.width = 640;',
     C4, 'nine tabs overflow the dialog right edge again'),
    ('pref_width_640_only', SHELL,
     '    opts.width = 720;\n    opts.no_close_button = true;',
     '    opts.width = 640;\n    opts.no_close_button = true;',
     C4, 'dialog stays 640pt wide with overflowing tabs'),

    # ---- body height budget, measurement, compact fit ----
    ('pref_body_budget_too_tall', SHELL,
     '        max_body = vh - 48.0 - (164.0 + tabs_h);',
     '        max_body = vh - 48.0 - (100.0 + tabs_h);',
     C4, 'body budget ignores the footer so the footer leaves the panel'),
    ('pref_body_never_compact', SHELL,
     '        if (!page_changed && shell->preferences_body_ready) {',
     '        if (!page_changed && shell->preferences_body_ready && shell->frames_built < 0) {',
     C4, 'short pages always take the full body height'),
    ('pref_body_always_max', SHELL,
     '            body_h = shell->preferences_body_need < max_body ? shell->preferences_body_need\n                                                             : max_body;',
     '            body_h = max_body;',
     C4, 'measured content height is ignored'),
    ('pref_body_never_measured', SHELL,
     '        } else if (content_r.h > 0.0f) {',
     '        } else if (content_r.h < 0.0f) {',
     C4, 'content height is never recorded from the previous frame'),
    ('pref_scroll_height_max_body', SHELL,
     '        so.height = CUI_PX((float)body_h);',
     '        so.height = CUI_PX((float)max_body);',
     C4, 'scroll viewport ignores the compact content height'),
    ('pref_no_always_bar', SHELL,
     '        so.always_bar = true;',
     '        so.always_bar = false;',
     C4, 'preferences scrollbar only appears while scrolling'),
    ('pref_no_gutter_padding', SHELL,
     '        body.pad_right = 10.0f; /* leave the scrollbar its own gutter */',
     '        (void)0; /* no scrollbar gutter */',
     C4, 'controls run into the scrollbar gutter'),
    ('pref_no_reset_on_page_change', SHELL,
     '            cui_scroll_to(ctx, "preferences-body", 0.0f);',
     '            (void)0;',
     C4, 'changing page keeps the previous scroll offset'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
