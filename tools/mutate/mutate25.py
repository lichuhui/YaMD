"""Mutations for the clipboard (TC-SHELL-024).

Run from anywhere:  python tools/mutate/mutate25.py
"""

from runner import run_suite

APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
UICUI = "src/shell/ui_cui.c"
FILES = [APP, SHELL, UICUI]

MUTATIONS = [
    (
        "nocopyclip",
        APP,
        "    yamd_ui_clipboard_set(app->ui, buf);\n    free(buf);\n    if (cut) {",
        "    (void)buf;\n    free(buf);\n    if (cut) {",
        "TC-SHELL-024",
        "Copy and Cut never write the clipboard",
    ),
    (
        "cutnodelete",
        APP,
        "    if (cut) {\n        if (!yamd_doc_backspace(&app->doc)) return 0;",
        "    if (cut && app->quit == 1) {\n        if (!yamd_doc_backspace(&app->doc)) return 0;",
        "TC-SHELL-024",
        "Cut copies but leaves the selection in place",
    ),
    (
        "copycuts",
        APP,
        "    case YAMD_CMD_COPY:\n        return clipboard_take(app, 0);",
        "    case YAMD_CMD_COPY:\n        return clipboard_take(app, 1);",
        "TC-SHELL-024",
        "Copy deletes the selection like Cut",
    ),
    (
        "pastenoreplace",
        APP,
        "    if (!yamd_doc_insert(&app->doc, buf, n)) {",
        "    if (!yamd_doc_replace(&app->doc, app->doc.caret, app->doc.caret, buf, n)) {",
        "TC-SHELL-024",
        "Paste inserts at the caret and leaves the selection behind",
    ),
    (
        "pasteeol",
        APP,
        "    buf = paste_newlines(clip, len, app->doc.eol, &n);",
        "    buf = paste_newlines(clip, len, YAMD_EOL_LF, &n);",
        "TC-SHELL-024",
        "pasted line breaks always become LF, whatever the document uses",
    ),
    (
        "nobadutf8",
        APP,
        "    if (!yamd_utf8_valid(clip, len)) {\n"
        "        snprintf(app->message, sizeof app->message, \"the clipboard is not valid UTF-8\");\n"
        "        return 0;\n"
        "    }\n",
        "",
        "TC-SHELL-024",
        "no UTF-8 check: the refusal loses its message",
    ),
    (
        "noemptyguard",
        APP,
        "    if (len == 0) return 1; /* an empty clipboard pastes nothing */",
        "    if (len == 0 && app->quit == 1) return 1; /* an empty clipboard pastes nothing */",
        "TC-SHELL-024",
        "an empty clipboard is still inserted (and marks the document modified)",
    ),
    (
        "emptywipes",
        APP,
        "    if (!buf) return 1; /* nothing selected: nothing to do */",
        "    if (!buf) { yamd_ui_clipboard_set(app->ui, \"\"); return 1; }",
        "TC-SHELL-024",
        "Copy with no selection wipes the clipboard",
    ),
    (
        "nocopykey",
        SHELL,
        "    { 0, CUI_KEY_C, YAMD_CMD_COPY },\n",
        "",
        "TC-SHELL-024",
        "Ctrl+C is not an accelerator: the canvas keeps it",
    ),
    (
        "capturekeys",
        SHELL,
        "        if (k_shortcuts[i].key == (cui_key)ev->raw && k_shortcuts[i].shift == (ev->shift != 0))\n"
        "            return 0;",
        "        if (k_shortcuts[i].key == (cui_key)ev->raw && k_shortcuts[i].shift == (ev->shift != 0))\n"
        "            return 1;",
        "TC-SHELL-024",
        "the accelerator filter lets the capture eat Ctrl+C anyway",
    ),
    (
        "clipheadless",
        UICUI,
        "        ui->clipboard = (char *)malloc(n + 1);\n"
        "        if (ui->clipboard) memcpy(ui->clipboard, text, n + 1);",
        "        (void)n;",
        "TC-SHELL-024",
        "the headless adapter's clipboard keeps nothing",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
