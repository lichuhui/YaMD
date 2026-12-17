"""Mutations for the upload process-tree hardening round (TC-IMG-111): a unique
environment tag surviving parent-PID spoofing/Job escape, and the retry after
OpenProcess is denied once so SeDebugPrivilege can be enabled."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

PR = "src/service/process.c"
FILES = [PR]

MUTATIONS = [
    ('env_tag_value_blank',
     PR,
     '    snprintf(tag_line, sizeof tag_line, "%s=%s", YAMD_UPLOAD_TAG_NAME, tag_value);\n',
     '    snprintf(tag_line, sizeof tag_line, "%s=%s", YAMD_UPLOAD_TAG_NAME, tag_value[0] ? "" : "");\n',
     'TC-IMG-111',
     'the root environment gets an empty tag value so no child matches it'),
    ('env_tag_not_passed_to_child',
     PR,
     '    if (!CreateProcessA(NULL, mutable_cmdline, NULL, NULL, TRUE,\n                        CREATE_NO_WINDOW | CREATE_SUSPENDED, env_block, NULL, &si, &pi)) {\n',
     '    if (!CreateProcessA(NULL, mutable_cmdline, NULL, NULL, TRUE,\n                        CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {\n',
     'TC-IMG-111',
     'the upload root starts with the inherited environment without the tag'),
    ('tag_needle_wrong_prefix',
     PR,
     '    const char *prefix = YAMD_UPLOAD_TAG_NAME "=";\n',
     '    const char *prefix = YAMD_UPLOAD_TAG_NAME "X=";\n',
     'TC-IMG-111',
     'the environment scan looks for a misspelled tag variable'),
    ('tag_needle_built_without_value',
     PR,
     '    wtag_len = process_win_build_wtag(tag_value, wtag, sizeof wtag / sizeof wtag[0]);\n',
     '    wtag_len = process_win_build_wtag("", wtag, sizeof wtag / sizeof wtag[0]);\n',
     'TC-IMG-111',
     'the environment scan only matches the tag name with an empty value'),
    ('tag_exact_entry_not_required',
     PR,
     '            if (j == wtag_len && i + wtag_len < count && env[i + wtag_len] == 0) {\n',
     '            if (j == wtag_len && i + wtag_len < count && env[i + wtag_len] != 0) {\n',
     'TC-IMG-111',
     'the environment scan rejects the exact tag entry and never matches'),
    ('tag_sweep_skipped_in_tree',
     PR,
     '        process_win_kill_tagged(wtag, wtag_len, root);\n',
     '        if (root == 0xFFFFFFFFul) process_win_kill_tagged(wtag, wtag_len, root);\n',
     'TC-IMG-111',
     'cancellation skips the environment-tag sweep and leaves a parent-spoofed child alive'),
    ('open_denied_retry_removed',
     PR,
     '        (void)process_win_enable_debug_privilege();\n        h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);\n        if (h && g_process_win_test_deny_pid == pid) g_process_win_test_deny_retried = 1;\n',
     '        (void)process_win_enable_debug_privilege();\n        if (h && g_process_win_test_deny_pid == pid) g_process_win_test_deny_retried = 1;\n',
     'TC-IMG-111',
     'a denied OpenProcess is never retried after the privilege-enable attempt'),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
