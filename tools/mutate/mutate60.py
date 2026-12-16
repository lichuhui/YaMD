"""Mutations for the AC-M5-2 fault matrix (replace failure / locked target)
and NFR-STAB-012 one-edit lossless round trip (TC-FILE-025 / TC-FILE-026)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FILE = "src/service/file.c"
FILES = [FILE]

MUTATIONS = [
    (
        "io_error_text_wrong",
        FILE,
        "    default: return \"I/O error\";\n",
        "    default: return \"io error\";\n",
        "TC-FILE-025",
        "an I/O failure is reported with different text",
    ),
    (
        "replace_failure_keeps_temp",
        FILE,
        "    if (r != YAMD_FS_OK) {\n"
        "        g_active->discard(g_active->user, temp);\n"
        "        if (err) snprintf(err, err_cap, \"cannot replace %s: %s\", target, result_text(r));\n",
        "    if (r != YAMD_FS_OK) {\n"
        "        if (err) snprintf(err, err_cap, \"cannot replace %s: %s\", target, result_text(r));\n",
        "TC-FILE-025",
        "a failed replace leaves the temporary file behind",
    ),
    (
        "replace_error_message_wrong",
        FILE,
        "        if (err) snprintf(err, err_cap, \"cannot replace %s: %s\", target, result_text(r));\n",
        "        if (err) snprintf(err, err_cap, \"cannot write %s: %s\", target, result_text(r));\n",
        "TC-FILE-025",
        "a replace failure is reported as a write failure",
    ),
    (
        "save_failure_clears_modified",
        FILE,
        "    if (!write_atomic(doc->path, payload, payload_len, err, err_cap)) {\n"
        "        free(payload);\n"
        "        return 0;\n"
        "    }\n",
        "    if (!write_atomic(doc->path, payload, payload_len, err, err_cap)) {\n"
        "        free(payload);\n"
        "        doc->modified = 0;\n"
        "        return 0;\n"
        "    }\n",
        "TC-FILE-025",
        "a failed save drops the unsaved marker",
    ),
    (
        "bom_offset_wrong",
        FILE,
        "        offset = 3;\n"
        "    }\n"
        "    if (encoded_len) memcpy(payload + offset, encoded, encoded_len);\n",
        "        offset = 0;\n"
        "    }\n"
        "    if (encoded_len) memcpy(payload + offset, encoded, encoded_len);\n",
        "TC-FILE-026",
        "a BOM document writes its encoded bytes over the BOM slot",
    ),
    (
        "payload_drops_last_byte",
        FILE,
        "    if (encoded_len) memcpy(payload + offset, encoded, encoded_len);\n",
        "    if (encoded_len > 1) memcpy(payload + offset, encoded, encoded_len - 1);\n",
        "TC-FILE-026",
        "the saved payload loses its last encoded byte",
    ),
    (
        "save_keeps_modified",
        FILE,
        "    free(payload);\n"
        "    doc->modified = 0;\n"
        "    return 1;\n",
        "    free(payload);\n"
        "    doc->modified = 1;\n"
        "    return 1;\n",
        "TC-FILE-025",
        "a successful save leaves the document marked modified",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
