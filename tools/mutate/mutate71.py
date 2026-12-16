"""Mutations for the code highlight cache pipeline (TC-CODE-004/005/006/007/008):
chunked session scanning, task queue cancellation, nested block paths and raw
source mapping, cache remapping across block-count changes, eviction outside
the visible range, and incremental update of a pending block."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

SYNTAX = "src/core/syntax.c"
TASK = "src/service/task.c"
MD_BLOCK = "src/core/md_block.c"
DOC_VIEW = "src/shell/doc_view.c"
FILES = [SYNTAX, TASK, MD_BLOCK, DOC_VIEW]

MUTATIONS = [
    (
        "scan_some_ignores_max",
        SYNTAX,
        "    while (s->scanned < s->lines && n < max_lines) {\n",
        "    while (s->scanned < s->lines) {\n",
        "TC-CODE-004",
        "scan_some scans every remaining line instead of a bounded chunk",
    ),
    (
        "begin_marks_complete",
        SYNTAX,
        "    s->complete = count == 0;\n",
        "    s->complete = 1;\n",
        "TC-CODE-004",
        "begin reports the session complete before any line is scanned",
    ),
    (
        "partial_update_skips_unscanned_prefix",
        SYNTAX,
        "    if (!old_complete && start > old_scanned) start = old_scanned;\n",
        "    if (!old_complete && start > old_scanned) start = changed_line;\n",
        "TC-CODE-004",
        "updating a partial session starts at the edit and leaves the unscanned gap empty",
    ),
    (
        "partial_update_early_stops",
        SYNTAX,
        "        if (had_old && old_complete && count == old_lines && i >= changed_line &&\n",
        "        if (had_old && count == old_lines && i >= changed_line &&\n",
        "TC-CODE-004",
        "updating a partial session stops early on an old end state it never scanned",
    ),
    (
        "task_cancel_queued_noop",
        TASK,
        "        if ((*pp)->user == user) {\n",
        "        if ((*pp)->user == user && q->stop) {\n",
        "TC-CODE-004",
        "cancelling a queued job leaves it in the queue",
    ),
    (
        "task_cancel_running_no_wait",
        TASK,
        "    while (q->busy && q->busy_user == user) tq_wait(q);\n",
        "    (void)0;\n",
        "TC-CODE-004",
        "cancelling a running job returns before its callback finished",
    ),
    (
        "task_busy_user_not_recorded",
        TASK,
        "        q->busy_user = arg;\n",
        "        q->busy_user = NULL;\n",
        "TC-CODE-004",
        "the running job's user is not recorded so cancel does not wait for it",
    ),
    (
        "nested_code_not_cached",
        DOC_VIEW,
        "    if (!top) return 0;\n    top_index = top->top_index;\n",
        "    if (!top || path_len != 0) return 0;\n    top_index = top->top_index;\n",
        "TC-CODE-006",
        "code blocks nested in a quote or list fall back to synchronous scanning",
    ),
    (
        "nested_edit_uses_source_offset",
        DOC_VIEW,
        "    raw = yamd_md_source_to_raw(node, edit_start);\n",
        "    raw = edit_start - node->content_start;\n",
        "TC-CODE-006",
        "nested edits compute the changed line from the source offset directly",
    ),
    (
        "source_to_raw_wrong_segment",
        MD_BLOCK,
        "        if (src < e0) return segs[i].raw_start + (src - s0);\n",
        "        if (src < e0) return segs[0].raw_start;\n",
        "TC-CODE-006",
        "the source-to-raw map always reports the first literal line",
    ),
    (
        "edit_clears_cache_on_block_count_change",
        DOC_VIEW,
        "    if (yamd_md_last_update_full(view->md)) {\n        doc_view_syntax_clear(view);\n        return;\n    }\n",
        "    if (yamd_md_last_update_full(view->md) || old_count != new_count) {\n        doc_view_syntax_clear(view);\n        return;\n    }\n",
        "TC-CODE-007",
        "a block-count change discards every cached session",
    ),
    (
        "edit_suffix_not_shifted",
        DOC_VIEW,
        "        if (entry->top_index >= old_end) {\n            entry->top_index += index_shift;\n            i++;\n            continue;\n        }\n",
        "        if (entry->top_index >= old_end) {\n            i++;\n            continue;\n        }\n",
        "TC-CODE-007",
        "cache entries after an inserted block keep their old top-level index",
    ),
    (
        "evict_disabled",
        DOC_VIEW,
        "        if (top < lo || top >= hi) {\n",
        "        if (top < lo && top >= hi) {\n",
        "TC-CODE-007",
        "cache entries outside the kept range are never evicted",
    ),
    (
        "evict_keeps_nothing",
        DOC_VIEW,
        "        if (top < lo || top >= hi) {\n",
        "        if (top >= lo || top < hi) {\n",
        "TC-CODE-007",
        "painting evicts the visible block's own cache entry",
    ),
    (
        "pending_edit_dropped",
        DOC_VIEW,
        "                    if (doc_view_syntax_pending_edit(view, i, lang, node, edit_start)) i++;\n",
        "                    doc_view_syntax_drop_index(view, i);\n",
        "TC-CODE-008",
        "an edit on a pending block drops the job instead of updating it",
    ),
    (
        "pending_edit_harvest_wrong_job",
        DOC_VIEW,
        "            if (j == job) {\n                found = 1;\n                break;\n            }\n",
        "            if (j != job) {\n                found = 1;\n                break;\n            }\n",
        "TC-CODE-008",
        "harvesting a cancelled job stops at another finished job",
    ),
    (
        "chunk_lines_unbounded",
        DOC_VIEW,
        "#define DOC_VIEW_HL_CHUNK_LINES 256\n",
        "#define DOC_VIEW_HL_CHUNK_LINES 1000000\n",
        "TC-CODE-005",
        "the worker scans a whole block in one chunk instead of bounded chunks",
    ),
    (
        "job_stops_after_one_chunk",
        DOC_VIEW,
        "    while (!yamd_syntax_session_complete(job->session)) {\n",
        "    while (job->chunks < 1) {\n",
        "TC-CODE-005",
        "the worker stops after its first chunk with the session incomplete",
    ),
    (
        "adopt_no_block_invalidation",
        DOC_VIEW,
        "            if (view->lazy) yamd_lazy_invalidate_block(view->lazy, entry->top_index);\n",
        "            (void)0;\n",
        "TC-CODE-005",
        "adopting a finished session does not invalidate the laid-out block",
    ),
    (
        "pending_layout_scans_inline",
        DOC_VIEW,
        "                return 1; /* still pending: plain for this layout pass */\n",
        "                *session = NULL;\n                return 0;\n",
        "TC-CODE-005",
        "a pending block falls back to synchronous inline scanning while waiting",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
