"""Mutations for the delayed background session write, window placement and
sidebar state (TC-FILE-011 / TC-FILE-011b).

The cases pin down the 2-second debounce and its reset on a new change, the
handoff to the background writer, the window/sidebar serialization and restore,
the version-1 compatibility read, and the exit write of the final state.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

APP = "src/shell/app.c"
SESS = "src/service/session.c"
FILES = [APP, SESS]

MUTATIONS = [
    (
        "write_delay_too_long",
        APP,
        "        app->session_due_at = now + 2.0;\n",
        "        app->session_due_at = now + 10.0;\n",
        "TC-FILE-011b",
        "the session waits ten seconds instead of two",
    ),
    (
        "change_does_not_reset_delay",
        APP,
        "        app->session_dirty = 1;\n"
        "        app->session_due_at = now + 2.0;\n",
        "        if (!app->session_dirty) app->session_due_at = now + 2.0;\n"
        "        app->session_dirty = 1;\n",
        "TC-FILE-011b",
        "a later change does not restart the quiet period",
    ),
    (
        "async_submit_skipped",
        APP,
        "        app->session_dirty = 0;\n"
        "        app_session_dispatch_async(app);\n",
        "        app->session_dirty = 0;\n"
        "        (void)app_session_dispatch_async;\n",
        "TC-FILE-011b",
        "a due session change is not handed to the background writer",
    ),
    (
        "window_x_not_encoded",
        SESS,
        "    put_u32(buf + 24, (uint32_t)win.x);\n",
        "    put_u32(buf + 24, 0u);\n",
        "TC-FILE-011b",
        "the session container drops the window x coordinate",
    ),
    (
        "sidebar_panel_not_encoded",
        SESS,
        "    put_u32(buf + 52, (uint32_t)side.panel);\n",
        "    put_u32(buf + 52, 0u);\n",
        "TC-FILE-011b",
        "the session container drops the sidebar's selected panel",
    ),
    (
        "window_restore_skipped",
        APP,
        "    if (sess->window.valid) {\n"
        "        app->window.valid = 1;\n",
        "    if (sess->window.valid && sess->window.width == 1) {\n"
        "        app->window.valid = 1;\n",
        "TC-FILE-011b",
        "a restored session does not apply its saved window placement",
    ),
    (
        "sidebar_restore_drops_panel",
        APP,
        "    app->sidebar.panel = sess->sidebar.panel;\n",
        "    app->sidebar.panel = YAMD_SIDEBAR_OUTLINE;\n",
        "TC-FILE-011b",
        "a restored session resets the sidebar to the outline panel",
    ),
    (
        "v1_session_refused",
        SESS,
        "    if (version == 1u) {\n"
        "        header_size = SESSION_V1_HEADER;\n",
        "    if (version == 99u) {\n"
        "        header_size = SESSION_V1_HEADER;\n",
        "TC-FILE-011",
        "a version-1 session file is no longer read",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
