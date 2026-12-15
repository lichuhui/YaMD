"""Mutations for the cross-application clipboard (TC-SHELL-025).

Run from anywhere:  python tools/mutate/mutate26.py
"""

from runner import run_suite

WIN32 = "third_party/cui/src/platform/cui_app_win32.c"
FILES = [WIN32]

MUTATIONS = [
    (
        "lfonly",
        WIN32,
        "        } else if (in[i] == L'\\n') {\n"
        "            out[o++] = L'\\r';\n"
        "            out[o++] = L'\\n';\n"
        "        } else {",
        "        } else if (in[i] == L'\\n') {\n"
        "            out[o++] = L'\\n';\n"
        "        } else {",
        "TC-SHELL-025",
        "the Win32 set hook writes LF into CF_UNICODETEXT (other apps expect CRLF)",
    ),
    (
        "crlfpass",
        WIN32,
        "                    for (char *p = buf; *p; p++) {\n"
        "                        if (p[0] == '\\r' && p[1] == '\\n') continue;",
        "                    for (char *p = buf; *p; p++) {\n"
        "                        if (p[0] == '\\r' && p[1] == '\\n' && w->width < 0) continue;",
        "TC-SHELL-025",
        "the Win32 get hook leaves CRLF in the string it returns",
    ),
    (
        "noplatform",
        WIN32,
        "    pi.set_clipboard = cui__win32_set_clip;\n"
        "    pi.get_clipboard = cui__win32_get_clip;",
        "    pi.set_clipboard = NULL;\n"
        "    pi.get_clipboard = NULL;",
        "TC-SHELL-025",
        "the Win32 backend installs no OS clipboard hooks (falls back to the cache)",
    ),
    (
        "nocache",
        WIN32,
        "                    cui__app_set_clipboard_cache(app, buf);\n"
        "                    free(buf);\n"
        "                    result = app->clipboard;",
        "                    (void)buf;\n"
        "                    free(buf);\n"
        "                    result = app->clipboard;",
        "TC-SHELL-025",
        "the Win32 get hook never stores the converted text, so it returns NULL",
    ),
]

if __name__ == "__main__":
    raise SystemExit(run_suite(MUTATIONS, FILES))
