"""Mutations for the background outline rebuild (TC-FILE-013 / TC-FILE-029)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

SHELL = "src/shell/shell.c"
FILES = [SHELL]

MUTATIONS = [
    (
        "outline_worker_parses_nothing",
        SHELL,
        '    outline_build(c, job->text ? job->text : "", job->text_len);\n',
        '    outline_build(c, job->text ? job->text : "", 0);\n',
        "TC-FILE-013",
        "the outline worker parses an empty range and returns no headings",
    ),
    (
        "outline_worker_drops_result",
        SHELL,
        "    job->outline = c;\n",
        "    outline_cache_clear(c);\n"
        "    free(c);\n",
        "TC-FILE-029",
        "the outline worker parses but never hands the result back",
    ),
    (
        "outline_frame_builds_inline",
        SHELL,
        "            if (shell->outline_tasks &&\n"
        "                yamd_task_queue_submit(shell->outline_tasks, shell_outline_work, job)) {\n",
        "            if (shell->outline_tasks && len == (size_t)-1 &&\n"
        "                yamd_task_queue_submit(shell->outline_tasks, shell_outline_work, job)) {\n",
        "TC-FILE-029",
        "the frame never queues the rebuild and falls back to parsing inline",
    ),
    (
        "outline_cache_ignores_key",
        SHELL,
        "    if (c->valid && c->tab_id == frame->active_tab_id && c->revision == frame->doc->revision) {\n",
        "    if (c->valid) {\n",
        "TC-FILE-013",
        "the outline cache ignores tab and revision and never refreshes",
    ),
    (
        "outline_cache_ignores_tab",
        SHELL,
        "    if (c->valid && c->tab_id == frame->active_tab_id && c->revision == frame->doc->revision) {\n",
        "    if (c->valid && c->revision == frame->doc->revision) {\n",
        "TC-FILE-029",
        "the outline cache is not keyed by tab: another tab at the same revision reuses it",
    ),
    (
        "outline_poll_skips_adopt",
        SHELL,
        "                        outline_cache_move(shell->outline_cache, job->outline);\n",
        "                        (void)job->outline;\n",
        "TC-FILE-029",
        "a finished outline rebuild is dropped instead of adopted",
    ),
    (
        "outline_poll_keeps_job",
        SHELL,
        "            if (job->kind == 3 && job == shell->outline_job) {\n"
        "                shell->outline_job = NULL;\n",
        "            if (job->kind == 3 && job == shell->outline_job) {\n",
        "TC-FILE-029",
        "adopting an outline result leaves the job marked as running",
    ),
    (
        "outline_worker_wrong_revision",
        SHELL,
        "    c->revision = job->revision;\n",
        "    c->revision = job->revision + 1;\n",
        "TC-FILE-029",
        "the adopted outline is stamped with the wrong revision and rebuilt again",
    ),
    (
        "outline_snapshot_missing",
        SHELL,
        "        job->text = len ? outline_snapshot(frame->doc, len) : NULL;\n",
        "        job->text = NULL;\n",
        "TC-FILE-029",
        "no text snapshot is taken, so the rebuild falls back to the UI thread",
    ),
    (
        "outline_forces_view_sync",
        SHELL,
        "    if (shell->render) {\n"
        "        (void)yamd_doc_view_sync(&shell->view, frame->doc);\n",
        "    if (shell->render || (show_sidebar && sb && sb->panel == YAMD_SIDEBAR_OUTLINE)) {\n"
        "        (void)yamd_doc_view_sync(&shell->view, frame->doc);\n",
        "TC-FILE-029",
        "the outline panel makes source mode sync the reading view on the UI thread",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
