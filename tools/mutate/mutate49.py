"""Mutations for the tab and session loops (TC-FILE-010/011).

Each mutation breaks one property the cases pin down: the tab strip's view
invalidation and duplicate-path check, the maybe-save prompt and its three
answers, closing the last tab, and the session container's serialization,
active/scroll capture and restore, and its version/magic/active validation.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
SESS = "src/service/session.c"
FILES = [APP, SHELL, SESS]

MUTATIONS = [
    (
        "noinvalidate",
        APP,
        "    yamd_doc_view_invalidate(&app->shell.view);\n",
        "",
        "TC-FILE-010",
        "switching tabs reuses the old parse when two fresh docs share a revision",
    ),
    (
        "nodedupe",
        APP,
        "            if (d && d->path && strcmp(d->path, path) == 0)\n"
        "                return yamd_app_select_tab(app, i);\n",
        "            if (d && d->path && strcmp(d->path, path) == 0)\n"
        "                break;\n",
        "TC-FILE-010",
        "opening an already-open path adds a duplicate tab instead of switching",
    ),
    (
        "nocloseprompt",
        APP,
        "    if (doc && doc->modified) {\n"
        "        app->shell.close_prompt_open = true;",
        "    if (doc && doc->modified && doc->len == 0) {\n"
        "        app->shell.close_prompt_open = true;",
        "TC-FILE-010",
        "closing a modified tab closes it without asking",
    ),
    (
        "canceldiscards",
        APP,
        "    } else if (choice != YAMD_CLOSE_DISCARD) {\n"
        "        return;\n"
        "    }\n",
        "    } else if (choice != YAMD_CLOSE_DISCARD && choice != YAMD_CLOSE_CANCEL) {\n"
        "        return;\n"
        "    }\n",
        "TC-FILE-010",
        "Cancel falls through and closes the tab",
    ),
    (
        "savewritesfile",
        APP,
        "    if (!yamd_file_save(doc, err, sizeof err)) {\n"
        "        snprintf(app->message, sizeof app->message, \"%s\", err);\n"
        "        yamd_log_write(YAMD_LOG_ERROR, \"%s\", err);\n"
        "        return 0;\n"
        "    }\n",
        "    if (doc->path && doc->path[0] == 0) {\n"
        "        snprintf(app->message, sizeof app->message, \"%s\", err);\n"
        "        yamd_log_write(YAMD_LOG_ERROR, \"%s\", err);\n"
        "        return 0;\n"
        "    }\n",
        "TC-FILE-010",
        "the close prompt's Save choice closes the tab without writing the file",
    ),
    (
        "lasttabnotreset",
        APP,
        "        yamd_doc_free(&app->doc);\n"
        "        yamd_doc_init(&app->doc);\n"
        "        app->doc.revision = old_rev + 1;\n",
        "        app->doc.revision = old_rev + 1;\n",
        "TC-FILE-010",
        "closing the last tab leaves the old document in place",
    ),
    (
        "savedialogwrongchoice",
        SHELL,
        "    if (cui_button_ex(ctx, \"Don't Save\", &button)) {\n"
        "        shell->close_choice = YAMD_CLOSE_DISCARD;",
        "    if (cui_button_ex(ctx, \"Don't Save\", &button)) {\n"
        "        shell->close_choice = YAMD_CLOSE_SAVE;",
        "TC-FILE-010",
        "the Don't Save button reports Save",
    ),
    (
        "exitwritesnosession",
        APP,
        "    if (app->started && app->session_path[0]) (void)yamd_app_save_session(app);\n",
        "    if (app->started && app->session_path[0]) { /* mutated */ }\n",
        "TC-FILE-011",
        "exiting no longer writes the session file",
    ),
    (
        "sessioncapturezero",
        APP,
        "    t->view_scroll = app->shell.view.requested_scroll;\n",
        "    t->view_scroll = 0.0;\n",
        "TC-FILE-011",
        "the active tab's scroll offset is not captured",
    ),
    (
        "sessionactivealways0",
        APP,
        "    sess.active = active_out;\n",
        "    sess.active = 0;\n",
        "TC-FILE-011",
        "the saved session always names the first tab active",
    ),
    (
        "sessionrestorescroll0",
        APP,
        "            meta.view_scroll = sess->tabs[i].view_scroll;\n",
        "            meta.view_scroll = 0.0;\n",
        "TC-FILE-011",
        "restoring a session drops the saved scroll offsets",
    ),
    (
        "sessionreadactive0",
        SESS,
        "    out.active = count > 0 ? (int)(active < count ? active : 0) : 0;\n",
        "    out.active = 0;\n"
        "    (void)active;\n",
        "TC-FILE-011",
        "reading the container ignores the active tab field",
    ),
    (
        "sessionversionignored",
        SESS,
        "    if (version != 1u || count > YAMD_SESSION_MAX_TABS) {\n",
        "    (void)version;\n"
        "    if (count > YAMD_SESSION_MAX_TABS) {\n",
        "TC-FILE-011",
        "a session file with a future version is accepted instead of refused",
    ),
    (
        "sessionmagicpartial",
        SESS,
        "    if (memcmp(header, \"YAMDSES1\", 8) != 0) {\n",
        "    if (memcmp(header, \"YAMDSES1\", 4) != 0) {\n",
        "TC-FILE-011",
        "only four magic bytes are checked, accepting a corrupted header",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
