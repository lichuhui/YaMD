"""Mutations for the background save writer (NFR-PERF-033, TC-FILE-027)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FILE = "src/service/file.c"
APP = "src/shell/app.c"
FILES = [FILE, APP]

MUTATIONS = [
    (
        "worker_never_writes",
        FILE,
        "        ok = write_atomic(j->path, j->payload, j->len, res.err, sizeof res.err);\n",
        "        ok = 0;\n        (void)j->payload;\n",
        "TC-FILE-027",
        "the save worker reports failure without writing",
    ),
    (
        "worker_failure_looks_saved",
        FILE,
        "        res.ok = ok;\n",
        "        res.ok = 1;\n",
        "TC-FILE-027",
        "a failed background write is reported as a successful result",
    ),
    (
        "poll_never_consumes",
        APP,
        "    if (!yamd_save_writer_poll(app->save_writer, &res)) return;\n",
        "    if (yamd_save_writer_poll(app->save_writer, &res)) return;\n",
        "TC-FILE-027",
        "the frame never collects a finished background save",
    ),
    (
        "flush_skips_poll",
        APP,
        "    app_save_poll(app);\n"
        "    if (app->save_pending.active) return 0;\n",
        "    if (app->save_pending.active) return 0;\n",
        "TC-FILE-027",
        "flush waits for the worker but never applies the result",
    ),
    (
        "edit_during_save_cleared",
        APP,
        "        int clear = same_path && doc->revision == rev;\n",
        "        int clear = same_path;\n",
        "TC-FILE-027",
        "an edit made while saving is marked saved anyway",
    ),
    (
        "async_save_keeps_snapshot",
        APP,
        "            if (is_active) {\n"
        "                app_recovery_clear(app, 1);\n",
        "            if (is_active) {\n"
        "                app_recovery_clear(app, 0);\n",
        "TC-FILE-027",
        "the recovery snapshot is not removed after a background save",
    ),
    (
        "large_doc_takes_sync_path",
        APP,
        "        if (app->doc.len >= YAMD_BG_SAVE_MIN_BYTES) {\n",
        "        if (app->doc.len == 0) {\n",
        "TC-FILE-027",
        "large documents save synchronously instead of in the background",
    ),
    (
        "apply_keeps_modified",
        FILE,
        "    if (clear_modified) doc->modified = 0;\n",
        "    (void)clear_modified;\n",
        "TC-FILE-027",
        "applying a save result leaves the document modified",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
