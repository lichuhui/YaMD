"""Mutations for wiring syntax highlighting into the reading view
(TC-CODE-004 view incremental update and TC-CODE-005 view two-phase paint):
background job submission/adoption, block invalidation, session reuse by the
layout, and the edited-line computation."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

DOC_VIEW = "src/shell/doc_view.c"
LAYOUT = "src/core/layout.c"
FILES = [DOC_VIEW, LAYOUT]

MUTATIONS = [
    (
        "wait_does_not_poll",
        DOC_VIEW,
        "    if (view->syntax_tasks) (void)yamd_task_queue_wait_idle(view->syntax_tasks);\n"
        "    doc_view_syntax_poll(view);\n"
        "}\n",
        "    if (view->syntax_tasks) (void)yamd_task_queue_wait_idle(view->syntax_tasks);\n"
        "}\n",
        "TC-CODE-005",
        "waiting for the worker never adopts the finished highlight",
    ),
    (
        "pending_scans_inline",
        DOC_VIEW,
        "            if (entry->job->len == len &&\n"
        "                (len == 0 || (entry->job->text && memcmp(entry->job->text, text, len) == 0)))\n"
        "                return 1; /* still pending: plain for this layout pass */\n",
        "            if (entry->job->len == len &&\n"
        "                (len == 0 || (entry->job->text && memcmp(entry->job->text, text, len) == 0)))\n"
        "                return 0; /* still pending: plain for this layout pass */\n",
        "TC-CODE-005",
        "a pending block falls back to the synchronous scan on its first paint",
    ),
    (
        "poll_generation_inverted",
        DOC_VIEW,
        "    if (job->generation == view->syntax_gen) {\n",
        "    if (job->generation != view->syntax_gen) {\n",
        "TC-CODE-005",
        "a finished background job is discarded as stale",
    ),
    (
        "adopt_does_not_invalidate_block",
        DOC_VIEW,
        "            view->syntax_last_ms = job->ms;\n"
        "            if (view->lazy) yamd_lazy_invalidate_block(view->lazy, entry->top_index);\n"
        "            adopted = 1;\n",
        "            view->syntax_last_ms = job->ms;\n"
        "            adopted = 1;\n",
        "TC-CODE-005",
        "adopting a session leaves the plain box cached so colour never appears",
    ),
    (
        "edit_clears_cache_instead_of_updating",
        DOC_VIEW,
        "            doc_view_syntax_on_edit(view, doc->edit_start);\n",
        "            doc_view_syntax_clear(view);\n",
        "TC-CODE-004",
        "an edit throws the session away and re-schedules a background job",
    ),
    (
        "edit_never_updates_session",
        DOC_VIEW,
        "                if (doc_view_edit_changed_line(node, lit, len, edit_start, &changed_line) &&\n"
        "                    yamd_syntax_session_update(entry->session, lit, len, changed_line,\n"
        "                                               &rescanned) == 0) {\n",
        "                if (doc_view_edit_changed_line(node, lit, len, edit_start, &changed_line) &&\n"
        "                    yamd_syntax_session_update(entry->session, lit, len, changed_line,\n"
        "                                               &rescanned) == 2) {\n",
        "TC-CODE-004",
        "the incremental update path never takes a successful session update",
    ),
    (
        "edited_line_always_zero",
        DOC_VIEW,
        "    while (i < off) {\n"
        "        if (s[i] == '\\r') {\n"
        "            line++;\n"
        "            i++;\n"
        "            if (i < off && s[i] == '\\n') i++;\n"
        "        } else if (s[i] == '\\n') {\n"
        "            line++;\n"
        "            i++;\n"
        "        } else {\n"
        "            i++;\n"
        "        }\n"
        "    }\n"
        "    return line;\n"
        "}\n",
        "    while (i < off) {\n"
        "        if (s[i] == '\\r') {\n"
        "            line++;\n"
        "            i++;\n"
        "            if (i < off && s[i] == '\\n') i++;\n"
        "        } else if (s[i] == '\\n') {\n"
        "            line++;\n"
        "            i++;\n"
        "        } else {\n"
        "            i++;\n"
        "        }\n"
        "    }\n"
        "    return line * 0;\n"
        "}\n",
        "TC-CODE-004",
        "an edit is attributed to line 0, leaving line 100's cached tokens stale",
    ),
    (
        "layout_session_matches_inverted",
        LAYOUT,
        "            if (cached && yamd_syntax_session_matches(cached, lang, s, len)) {\n",
        "            if (cached && !yamd_syntax_session_matches(cached, lang, s, len)) {\n",
        "TC-CODE-005",
        "a ready cached session is rejected as stale and the block stays plain",
    ),
    (
        "layout_precomputed_spans_ignored",
        LAYOUT,
        "    if (use_pre || (lang && !yamd_syntax_is_plain(lang) && syn_state)) {\n",
        "    if (!use_pre && lang && !yamd_syntax_is_plain(lang) && syn_state) {\n",
        "TC-CODE-005",
        "the precomputed session spans are not turned into coloured runs",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
