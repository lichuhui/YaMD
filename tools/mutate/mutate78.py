"""Mutations for the code block controls round (TC-CODE-009): language info
editing, collapse to a hover label, copy button, read-only field and the app's
pending requests."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

PR = "src/core/edit_rules.c"
SH = "src/shell/shell.c"
AP = "src/shell/app.c"
FILES = [PR, SH, AP]

MUTATIONS = [
    ('core_trim_start_removed',
     PR,
     "    while (s[start] == ' ' || s[start] == '\\t') start++;\n",
     "    while (start == 9999 && (s[start] == ' ' || s[start] == '\\t')) start++;\n",
     'TC-CODE-009',
     'leading whitespace in the requested language is kept and rewrites the fence'),
    ('core_newline_allowed',
     PR,
     "        if (s[i] == '\\r' || s[i] == '\\n' || ((unsigned char)s[i] < 0x20 && s[i] != '\\t'))\n            return 0;\n",
     "        if (((unsigned char)s[i] < 0x20 && s[i] != '\\t' && s[i] != '\\r' && s[i] != '\\n'))\n            return 0;\n",
     'TC-CODE-009',
     'a line break in the language is accepted and breaks the opening fence'),
    ('core_backtick_in_backtick_fence_allowed',
     PR,
     "    if (block->fence_char == '`' && strchr(lang, '`')) {\n",
     "    if (block->fence_char != '`' && strchr(lang, '`')) {\n",
     'TC-CODE-009',
     'a backtick inside a backtick fence info string is accepted'),
    ('core_noop_check_removed',
     PR,
     "    if (line_end - fence_end == i && (i == 0 || memcmp(src + fence_end, repl, i) == 0)) {\n",
     "    if (line_end - fence_end == 999999 && (i == 0 || memcmp(src + fence_end, repl, i) == 0)) {\n",
     'TC-CODE-009',
     'setting the language already present is not treated as a no-op'),
    ('core_replace_wipes_fence',
     PR,
     "    ok = yamd_doc_replace(doc, fence_end, line_end, repl, i);\n",
     "    ok = yamd_doc_replace(doc, block->start, line_end, repl, i);\n",
     'TC-CODE-009',
     'setting the language replaces the opening fence characters too'),
    ('shell_never_collapses',
     SH,
     "    show_input = editing || empty;\n",
     "    show_input = 1;\n",
     'TC-CODE-009',
     'a hovered non-empty code block never collapses its field to a label'),
    ('shell_editing_always_false',
     SH,
     "    editing = target == active;\n",
     "    editing = 0;\n",
     'TC-CODE-009',
     'an active code block never expands its language field'),
    ('shell_label_click_focuses_zero',
     SH,
     "            shell->code_focus_offset = bs;\n",
     "            shell->code_focus_offset = 0;\n",
     'TC-CODE-009',
     'clicking the collapsed language label puts the caret outside the block'),
    ('shell_copy_clears_clipboard',
     SH,
     "                yamd_ui_clipboard_set(ui, copy);\n",
     "                yamd_ui_clipboard_set(ui, \"\");\n",
     'TC-CODE-009',
     'the Copy button puts an empty string on the clipboard'),
    ('shell_readonly_input_enabled',
     SH,
     "        io.disabled = ro != 0;\n",
     "        io.disabled = 0;\n",
     'TC-CODE-009',
     'the language field accepts focus in a read-only document'),
    ('shell_editing_flag_always_one',
     SH,
     "    shell->code_ui_editing = show_input ? 1 : 0;\n",
     "    shell->code_ui_editing = 1;\n",
     'TC-CODE-009',
     'the shell reports an expanded field even when the label is shown'),
    ('app_language_wrong_block',
     AP,
     "        if (!yamd_doc_readonly(&app->doc) && yamd_edit_set_code_language(&app->doc, bi, lang))\n",
     "        if (!yamd_doc_readonly(&app->doc) && yamd_edit_set_code_language(&app->doc, bi + 99, lang))\n",
     'TC-CODE-009',
     'the language typed into the field is applied to a nonexistent block'),
    ('app_copy_message_cleared',
     AP,
     "        snprintf(app->message, sizeof app->message, \"Copied code\");\n",
     "        app->message[0] = '\\0';\n",
     'TC-CODE-009',
     'Copying a code block leaves no status message'),
    ('app_focus_offset_zero',
     AP,
     "        app->doc.caret = app->doc.anchor = at;\n",
     "        app->doc.caret = app->doc.anchor = 0;\n",
     'TC-CODE-009',
     'clicking the language label does not move the caret into the code block'),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
