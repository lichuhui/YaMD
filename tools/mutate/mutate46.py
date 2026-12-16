"""Mutations for the M5 file-service loops (TC-FILE-001..005).

Each mutation breaks one property the new cases pin down: newline majority and
CRLF counting, the lossless encoding round trip, the replace step of an atomic
save, temporary-file cleanup, and preserving the unsaved state on failure.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

TEXT = "src/core/text_util.c"
FILE = "src/service/file.c"
FILES = [TEXT, FILE]

MUTATIONS = [
    (
        "crlfnotmajority",
        TEXT,
        "    if (crlf > lf && crlf >= cr) return YAMD_EOL_CRLF;",
        "    if (crlf > lf && crlf >= cr) return YAMD_EOL_LF;",
        "TC-FILE-001",
        "a CRLF-majority file is reported as LF",
    ),
    (
        "tieschoosecrlf",
        TEXT,
        "    if (crlf > lf && crlf >= cr) return YAMD_EOL_CRLF;",
        "    if (crlf >= lf && crlf >= cr) return YAMD_EOL_CRLF;",
        "TC-FILE-001",
        "a tie between LF and CRLF is resolved to CRLF instead of LF",
    ),
    (
        "encodedfilegetsbom",
        FILE,
        "    doc->encoding = encoding;\n"
        "    doc->bom = 0;\n"
        "    return finish_open(doc, path, err, err_cap);",
        "    doc->encoding = encoding;\n"
        "    doc->bom = 1;\n"
        "    return finish_open(doc, path, err, err_cap);",
        "TC-FILE-002",
        "a non-UTF-8 file reports a BOM and saving prepends one",
    ),
    (
        "saveremaysmodified",
        FILE,
        "    doc->modified = 0;\n"
        "    return 1;\n"
        "}\n"
        "\n"
        "const char *yamd_file_base_name",
        "    doc->modified = 1;\n"
        "    return 1;\n"
        "}\n"
        "\n"
        "const char *yamd_file_base_name",
        "TC-FILE-002",
        "a successful save leaves the document marked modified",
    ),
    (
        "saveskipsreplace",
        FILE,
        "    r = g_active->replace(g_active->user, temp, doc->path);",
        "    r = YAMD_FS_OK;",
        "TC-FILE-003",
        "save reports success without replacing the target file",
    ),
    (
        "writefailureskipscleanup",
        FILE,
        "        if (temp[0] && g_active->discard) g_active->discard(g_active->user, temp);",
        "        if (temp[0] && g_active->discard) (void)temp;",
        "TC-FILE-005",
        "a failed write leaves the half-written temporary file behind",
    ),
    (
        "writefailureclearsmodified",
        FILE,
        "        if (temp[0] && g_active->discard) g_active->discard(g_active->user, temp);\n"
        "        if (err) snprintf(err, err_cap, \"cannot write %s: %s\", doc->path, result_text(r));",
        "        if (temp[0] && g_active->discard) g_active->discard(g_active->user, temp);\n"
        "        doc->modified = 0;\n"
        "        if (err) snprintf(err, err_cap, \"cannot write %s: %s\", doc->path, result_text(r));",
        "TC-FILE-004",
        "a failed save clears the modified flag",
    ),
    (
        "writefailuredeletesoriginal",
        FILE,
        "        if (temp[0] && g_active->discard) g_active->discard(g_active->user, temp);\n"
        "        if (err) snprintf(err, err_cap, \"cannot write %s: %s\", doc->path, result_text(r));",
        "        if (temp[0] && g_active->discard) g_active->discard(g_active->user, doc->path);\n"
        "        if (err) snprintf(err, err_cap, \"cannot write %s: %s\", doc->path, result_text(r));",
        "TC-FILE-005",
        "the cleanup after a failed write removes the original instead of the temp",
    ),
    (
        "accessmessagelost",
        FILE,
        "    case YAMD_FS_ACCESS: return \"access denied\";",
        "    case YAMD_FS_ACCESS: return \"I/O error\";",
        "TC-FILE-004",
        "a read-only destination is reported without the access-denied reason",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
