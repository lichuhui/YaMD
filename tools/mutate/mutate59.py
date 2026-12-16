"""Mutations for the background recovery snapshot writer (NFR-PERF-034,
TC-FILE-024 and the recovery cases)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

RECOVERY = "src/service/recovery.c"
APP = "src/shell/app.c"
FILES = [RECOVERY, APP]

MUTATIONS = [
    (
        "snapshot_magic_wrong",
        RECOVERY,
        "    memcpy(header, \"YAMDREC1\", 8);\n",
        "    memcpy(header, \"YAMDRECX\", 8);\n",
        "TC-FILE-024",
        "serialized snapshots carry the wrong magic",
    ),
    (
        "snapshot_text_len_wrong",
        RECOVERY,
        "    put_u64(header + 56, (uint64_t)text_len);\n",
        "    put_u64(header + 56, (uint64_t)(text_len + 1));\n",
        "TC-FILE-024",
        "serialized snapshots declare one byte more text than they carry",
    ),
    (
        "writer_never_writes",
        RECOVERY,
        "                ok = write_atomic_file(j->file, j->data, j->len, err, sizeof err);\n",
        "                ok = 0;\n                (void)j->data;\n",
        "TC-FILE-024",
        "the worker reports every snapshot write as failed without writing",
    ),
    (
        "writer_remove_keeps_file",
        RECOVERY,
        "    if (remove(file_path) == 0 || errno == ENOENT) return 1;\n",
        "    if (1) return 1;\n",
        "TC-FILE-024",
        "the writer removal reports success without deleting the snapshot",
    ),
    (
        "snapshot_path_rejects",
        RECOVERY,
        "    if (!dir || !dir[0] || !out || cap == 0) return 0;\n"
        "    snapshot_path_for(dir, original_path, out, cap);\n"
        "    return 1;\n",
        "    if (!dir || !dir[0] || !out || cap == 0) return 0;\n"
        "    snapshot_path_for(dir, original_path, out, cap);\n"
        "    return 0;\n",
        "TC-FILE-024",
        "the snapshot file path helper always reports failure",
    ),
    (
        "app_submit_drops_snapshot",
        APP,
        "    if (!yamd_recovery_writer_submit(app->recovery_writer, file, data, len, err, err_cap)) {\n"
        "        free(data);\n"
        "        return 0;\n"
        "    }\n"
        "    return 1;\n",
        "    free(data);\n"
        "    return 1;\n",
        "TC-FILE-024",
        "the frame reports a scheduled snapshot without queueing it",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
