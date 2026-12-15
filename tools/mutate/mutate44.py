"""Mutations for the D-L edit-latency case (TC-WYS-018).

The case is mostly a measurement. These mutations target the structural half
that keeps the measurement honest: edits that never land, a view that counts an
incremental patch as a full parse, and an insert that does not move the caret.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

APP = "src/shell/app.c"
EDITOR = "src/shell/editor_view.c"
DOC_VIEW = "src/shell/doc_view.c"
DOC = "src/core/doc.c"
FILES = [APP, EDITOR, DOC_VIEW, DOC]

MUTATIONS = [
    (
        "typedtextdropped",
        EDITOR,
        "int yamd_editor_text(yamd_doc *doc, const char *utf8, size_t len) {\n"
        "    return yamd_doc_insert(doc, utf8, len);\n"
        "}",
        "int yamd_editor_text(yamd_doc *doc, const char *utf8, size_t len) {\n"
        "    (void)doc;\n"
        "    (void)utf8;\n"
        "    (void)len;\n"
        "    return 0;\n"
        "}",
        "TC-WYS-018",
        "typed characters never reach the document",
    ),
    (
        "renderedbackspacedropped",
        APP,
        "            else if (ev->key == YAMD_UI_KEY_BACKSPACE)\n"
        "                changed = yamd_edit_backspace_md(&app->doc, rendered_md(app));",
        "            else if (ev->key == YAMD_UI_KEY_BACKSPACE)\n"
        "                changed = 0;",
        "TC-WYS-018",
        "Backspace in the rendered view leaves the typed character in place",
    ),
    (
        "incrementalcountedasfullparse",
        DOC_VIEW,
        "            view->source_len = doc->len;\n"
        "            view->source_revision = doc->revision;",
        "            view->source_len = doc->len;\n"
        "            view->parse_ms += 1.0;\n"
        "            view->source_revision = doc->revision;",
        "TC-WYS-018",
        "an incremental patch bumps the full-parse timing the case checks",
    ),
    (
        "insertdoesnotmovecaret",
        DOC,
        "    ok = replace_range(doc, start, end, text, len, 1);\n"
        "    if (implicit) yamd_doc_end_transaction(doc);\n"
        "    return ok;\n"
        "}\n"
        "\n"
        "int yamd_doc_backspace",
        "    ok = replace_range(doc, start, end, text, len, 0);\n"
        "    if (implicit) yamd_doc_end_transaction(doc);\n"
        "    return ok;\n"
        "}\n"
        "\n"
        "int yamd_doc_backspace",
        "TC-WYS-018",
        "inserting text leaves the caret before it, so the cycle no longer restores the text",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
