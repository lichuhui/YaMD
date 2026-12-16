"""Mutations for the external-change loops (TC-FILE-006/007).

Each mutation breaks one property the two cases pin down: the 2-second poll
cadence, content-digest confirmation, the save-time refusal, the conflict
dialog and each of its three choices, the copy path, and identity refresh.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

FILE = "src/service/file.c"
APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
FILES = [FILE, APP, SHELL]

MUTATIONS = [
    (
        "polltheveryframe",
        APP,
        "    if (now < app->external_check_at) return;\n"
        "    app->external_check_at = now + 2.0;",
        "    if (now < app->external_check_at) return;\n"
        "    app->external_check_at = now;",
        "TC-FILE-006",
        "the poll interval becomes every frame instead of two seconds",
    ),
    (
        "pollonlyonce",
        APP,
        "    if (now < app->external_check_at) return;\n"
        "    app->external_check_at = now + 2.0;",
        "    if (now < app->external_check_at) return;\n"
        "    app->external_check_at = 1.0e30;",
        "TC-FILE-006",
        "after the first reload the identity is never checked again",
    ),
    (
        "reloaddirtydoc",
        APP,
        "    if (app->doc.modified) return;",
        "    if (!app->doc.modified) return;",
        "TC-FILE-006",
        "the poll reloads only modified documents and leaves clean ones stale",
    ),
    (
        "digestnotchecked",
        FILE,
        "        differs = !((uint64_t)len == doc->identity.size &&\n"
        "                    yamd_file_digest(data, len) == doc->identity.digest);",
        "        differs = 1;",
        "TC-FILE-006",
        "a rewritten file with the same bytes is treated as changed",
    ),
    (
        "quicksizeonly",
        FILE,
        "        if (size == doc->identity.size && mtime == doc->identity.mtime) return 0;",
        "        if (size == doc->identity.size) return 0;",
        "TC-FILE-006",
        "the quick check ignores mtime, so same-size external edits go unnoticed",
    ),
    (
        "savenocheck",
        FILE,
        "        if (changed) {",
        "        if (changed && overwrite_external) {",
        "TC-FILE-006",
        "a normal save overwrites an externally changed file",
    ),
    (
        "identitynotupdatedonsave",
        FILE,
        "        identity_record(&doc->identity, payload, payload_len, mtime, have_mtime);",
        "        (void)mtime; (void)have_mtime;",
        "TC-FILE-007",
        "a successful save leaves the old identity, so the file looks changed forever",
    ),
    (
        "saveopensnodialog",
        APP,
        "            app->shell.conflict_open = true;\n"
        "            app->shell.conflict_choice = YAMD_CONFLICT_NONE;",
        "            app->shell.conflict_open = false;\n"
        "            app->shell.conflict_choice = YAMD_CONFLICT_NONE;",
        "TC-FILE-007",
        "Save on a conflict never opens the three-choice dialog",
    ),
    (
        "keepminechoosereload",
        APP,
        "        if (!yamd_file_save_overwrite(&app->doc, err, sizeof err)) {",
        "        if (!yamd_file_reload(&app->doc, err, sizeof err)) {",
        "TC-FILE-007",
        "the keep-my-edits choice reloads the disk version instead of overwriting",
    ),
    (
        "savecopywritesoriginal",
        FILE,
        "    ok = write_atomic(copy_path, payload, payload_len, err, err_cap);",
        "    ok = write_atomic(doc->path, payload, payload_len, err, err_cap);",
        "TC-FILE-007",
        "the save-copy choice replaces the original file instead of making a copy",
    ),
    (
        "copychoiceoverwrites",
        SHELL,
        "    if (cui_button_ex(ctx, \"Save a Copy\", &button)) {\n"
        "        shell->conflict_choice = YAMD_CONFLICT_SAVE_COPY;",
        "    if (cui_button_ex(ctx, \"Save a Copy\", &button)) {\n"
        "        shell->conflict_choice = YAMD_CONFLICT_KEEP_MINE;",
        "TC-FILE-007",
        "the third dialog button performs the overwrite choice",
    ),
    (
        "reloadkeepsmodified",
        FILE,
        "    doc->caret = caret;\n"
        "    doc->anchor = anchor;\n"
        "    doc->modified = 0;\n"
        "    return 1;",
        "    doc->caret = caret;\n"
        "    doc->anchor = anchor;\n"
        "    doc->modified = 1;\n"
        "    return 1;",
        "TC-FILE-007",
        "reloading the disk version leaves the document marked modified",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
