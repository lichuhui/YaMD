"""Mutations for the outline limitation fixes (blank-line join, heading-keyed
collapse, nested container markers, Flat in the session) and the resumable
soak state (TC-FILE-030 / TC-FILE-011 / TC-FILE-011b)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
SESSION = "src/service/session.c"
FILES = [SHELL, APP, SESSION]

MUTATIONS = [
    (
        "blank_separator_off",
        APP,
        "        if (top_level && flen > 0) {\n",
        "        if (!top_level && flen > 0) {\n",
        "TC-FILE-030",
        "top-level moves no longer keep a blank line between sections",
    ),
    (
        "trailing_newline_not_trimmed",
        APP,
        "        if (actual > desired) flen -= actual - desired;\n",
        "        if (actual > desired && desired == (size_t)-1) flen -= actual - desired;\n",
        "TC-FILE-030",
        "a section moved to the end keeps the extra trailing blank line",
    ),
    (
        "collapse_keyed_by_index",
        SHELL,
        "        c->items[k].key = base + (uint64_t)occ * 0x9E3779B97F4A7C15ull;\n",
        "        c->items[k].key = (uint64_t)(k + 1);\n"
        "        (void)base;\n"
        "        (void)occ;\n",
        "TC-FILE-030",
        "folded headings are keyed by list position and shift when a heading is inserted before",
    ),
    (
        "nested_heading_keeps_inner_start",
        SHELL,
        "        c->items[k].start = ls;\n",
        "        (void)ls;\n",
        "TC-FILE-030",
        "a quote-nested heading's section starts after its container marker",
    ),
    (
        "session_flat_not_written",
        SESSION,
        "    put_u32(buf + 60, (uint32_t)side.outline_flat);\n",
        "    put_u32(buf + 60, 0u);\n",
        "TC-FILE-011",
        "the session writes the Flat flag as zero",
    ),
    (
        "app_restore_flat_missing",
        APP,
        "    app->shell.outline_flat = app->sidebar.outline_flat;\n",
        "    (void)0;\n",
        "TC-FILE-011b",
        "a restored session does not apply the Flat flag to the outline panel",
    ),
    (
        "app_flat_sync_missing",
        APP,
        "    if (app->shell.outline_flat != app->sidebar.outline_flat)\n"
        "        app->sidebar.outline_flat = app->shell.outline_flat ? 1 : 0;\n",
        "    /* flat sync removed by mutation */\n",
        "TC-FILE-011b",
        "toggling Flat in the panel never reaches the sidebar/session state",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
