"""Mutations for background workspace scan, search and quick-open index
(TC-FILE-028 and the panel cases that consume background results)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

TASK = "src/service/task.c"
SEARCH = "src/service/search.c"
WS = "src/service/workspace.c"
APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
FILES = [TASK, SEARCH, WS, APP, SHELL]

MUTATIONS = [
    (
        "task_completion_not_queued",
        TASK,
        "        if (q->done_count < q->done_cap) q->done[q->done_count++] = arg;\n",
        "        (void)arg;\n",
        "TC-FILE-028",
        "finished tasks never reach the poll queue",
    ),
    (
        "search_reports_cancelled_as_done",
        SEARCH,
        "    return cancel && *cancel ? 0 : 1;\n",
        "    return 1;\n",
        "TC-FILE-028",
        "a cancelled search reports completion",
    ),
    (
        "refresh_reports_cancelled_as_done",
        WS,
        "    return cancel && *cancel ? 0 : 1;\n",
        "    return 1;\n",
        "TC-FILE-028",
        "an interrupted workspace refresh reports completion",
    ),
    (
        "workspace_poll_skips_adopt",
        APP,
        "                yamd_workspace_adopt(&app->workspace, &job->scanned);\n",
        "                (void)job->scanned;\n",
        "TC-FILE-028",
        "a finished workspace scan is dropped instead of adopted",
    ),
    (
        "rescan_request_ignored",
        APP,
        "    if (app->shell.workspace_rescan_request) {\n"
        "        app->shell.workspace_rescan_request = 0;\n"
        "        app_workspace_submit_scan(app);\n"
        "    }\n",
        "    if (app->shell.workspace_rescan_request) app->shell.workspace_rescan_request = 0;\n",
        "TC-FILE-012",
        "sort/filter changes never start a background rescan",
    ),
    (
        "quick_worker_builds_nothing",
        SHELL,
        "    (void)yamd_workspace_walk_markdown(job->root, quick_walk_visit, job);\n",
        "    (void)job->root;\n",
        "TC-FILE-014",
        "the quick-open index worker returns an empty index",
    ),
    (
        "search_worker_skips_search",
        SHELL,
        "    (void)yamd_search_run_interruptible(job->root, job->query, job->case_sensitive,\n"
        "                                        job->whole_word, &job->results, &job->cancelled);\n",
        "    (void)job->root;\n",
        "TC-FILE-017",
        "the search worker returns without searching",
    ),
    (
        "shell_frame_does_not_poll",
        SHELL,
        "    /* Apply finished background search / quick-open jobs before building. */\n"
        "    shell_tasks_poll(shell);\n",
        "    /* Polling disabled by mutation. */\n",
        "TC-FILE-017",
        "the frame never applies finished search/quick-open jobs",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
