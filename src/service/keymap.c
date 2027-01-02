#include "service/keymap.h"
#include "support/path.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#endif

static int km_ci_equal(const char *a, size_t alen, const char *b, size_t blen) {
    size_t i;
    if (alen != blen) return 0;
    for (i = 0; i < alen; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
    return 1;
}

static const char *const k_key_names[YAMD_HOTKEY_KEY_COUNT] = {
    "",
    "Tab", "Enter", "Esc", "Backspace", "Delete", "Space",
    "Left", "Right", "Up", "Down", "Home", "End", "PgUp", "PgDn",
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
    "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "-", "=", ",", ".", "/",
    "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
    "[", "]", ";", "'", "\\", "`"
};

/* Built-in default accelerators (docs/03 §3.8.1/3.8.2). The table mirrors
 * what the shell used to keep locally, moved here so that a keybindings.jsonc
 * override replaces a row rather than competing with a second table. */
static const struct {
    yamd_command cmd;
    int mods;
    yamd_hotkey_key key;
} k_defaults[] = {
    { YAMD_CMD_SAVE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_S },
    { YAMD_CMD_NEW, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_N },
#if defined(__APPLE__)
    { YAMD_CMD_NEW_TAB, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_T },
    { YAMD_CMD_TABLE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT, YAMD_HOTKEY_KEY_T },
#else
    { YAMD_CMD_NEW_TAB, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT, YAMD_HOTKEY_KEY_T },
    { YAMD_CMD_TABLE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_T },
#endif
    { YAMD_CMD_OPEN, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_O },
    { YAMD_CMD_SAVE_AS, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_S },
    { YAMD_CMD_QUICK_OPEN, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_P },
    /* FR-CMD-003: command palette (docs/03 §3.8.1). */
    { YAMD_CMD_COMMAND_PALETTE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_P },
    { YAMD_CMD_REOPEN_CLOSED, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_T },
    { YAMD_CMD_NEW_WINDOW, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_N },
    { YAMD_CMD_READ_ONLY, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT, YAMD_HOTKEY_KEY_R },
    { YAMD_CMD_UNDO, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_Z },
    { YAMD_CMD_REDO, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_Z },
    { YAMD_CMD_SOURCE_MODE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_SLASH },
    { YAMD_CMD_SIDEBAR_TOGGLE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_L },
    { YAMD_CMD_SIDEBAR_OUTLINE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_1 },
    { YAMD_CMD_SIDEBAR_FILES, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_2 },
    { YAMD_CMD_SIDEBAR_TREE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_3 },
    { YAMD_CMD_SIDEBAR_SEARCH, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_F },
    { YAMD_CMD_FIND, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_F },
    { YAMD_CMD_REPLACE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_H },
    { YAMD_CMD_FIND_NEXT, 0, YAMD_HOTKEY_KEY_F3 },
    { YAMD_CMD_FIND_PREV, YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_F3 },
    { YAMD_CMD_FOCUS_MODE, 0, YAMD_HOTKEY_KEY_F8 },
    { YAMD_CMD_TYPEWRITER_MODE, 0, YAMD_HOTKEY_KEY_F9 },
    { YAMD_CMD_FULLSCREEN, 0, YAMD_HOTKEY_KEY_F11 },
    { YAMD_CMD_TYPEWRITER_STRICT, YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_F9 },
    { YAMD_CMD_COPY, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_C },
    { YAMD_CMD_CUT, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_X },
    { YAMD_CMD_PASTE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_V },
    { YAMD_CMD_PASTE_PLAIN, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_V },
    { YAMD_CMD_BOLD, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_B },
    { YAMD_CMD_ITALIC, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_I },
    { YAMD_CMD_CODE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_GRAVE },
    { YAMD_CMD_LINK, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_K },
    { YAMD_CMD_CODE_BLOCK, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_K },
#if defined(__APPLE__)
    { YAMD_CMD_IMAGE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_CTRL, YAMD_HOTKEY_KEY_I },
    { YAMD_CMD_STRIKE, YAMD_HOTKEY_MOD_CTRL | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_GRAVE },
#else
    { YAMD_CMD_IMAGE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_I },
    { YAMD_CMD_STRIKE, YAMD_HOTKEY_MOD_ALT | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_5 },
#endif
    { YAMD_CMD_PREFERENCES, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_COMMA },
    { YAMD_CMD_TABLE_INSERT_ROW, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_ENTER },
    { YAMD_CMD_TABLE_DELETE_ROW, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_BACKSPACE },
    { YAMD_CMD_TABLE_MOVE_ROW_UP, YAMD_HOTKEY_MOD_ALT, YAMD_HOTKEY_KEY_UP },
    { YAMD_CMD_TABLE_MOVE_ROW_DOWN, YAMD_HOTKEY_MOD_ALT, YAMD_HOTKEY_KEY_DOWN },
    { YAMD_CMD_PARAGRAPH, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_0 },
    { YAMD_CMD_HEADING_1, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_1 },
    { YAMD_CMD_HEADING_2, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_2 },
    { YAMD_CMD_HEADING_3, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_3 },
    { YAMD_CMD_HEADING_4, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_4 },
    { YAMD_CMD_HEADING_5, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_5 },
    { YAMD_CMD_HEADING_6, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_6 },
    /* Remaining Typora default accelerators (docs/03 §3.8.1, FR-CMD-001). */
    { YAMD_CMD_UNDERLINE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_U },
#if defined(__APPLE__)
    { YAMD_CMD_QUOTE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT, YAMD_HOTKEY_KEY_Q },
    { YAMD_CMD_MATH_BLOCK, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT, YAMD_HOTKEY_KEY_B },
    { YAMD_CMD_ORDERED_LIST, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT, YAMD_HOTKEY_KEY_O },
    { YAMD_CMD_UNORDERED_LIST, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT, YAMD_HOTKEY_KEY_U },
#else
    { YAMD_CMD_QUOTE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_Q },
    { YAMD_CMD_MATH_BLOCK, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_M },
    { YAMD_CMD_ORDERED_LIST, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_LEFT_BRACKET },
    { YAMD_CMD_UNORDERED_LIST, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_RIGHT_BRACKET },
#endif
    { YAMD_CMD_INDENT, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_LEFT_BRACKET },
    { YAMD_CMD_OUTDENT, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_RIGHT_BRACKET },
    { YAMD_CMD_HEADING_PROMOTE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_EQUAL },
    { YAMD_CMD_HEADING_DEMOTE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_MINUS },
    { YAMD_CMD_CLEAR_FORMAT, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_BACKSLASH },
    { YAMD_CMD_SELECT_LINE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_L },
    { YAMD_CMD_SELECT_WORD, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_D },
    { YAMD_CMD_DELETE_WORD, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_D },
    { YAMD_CMD_SELECT_STYLE_RANGE, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_E },
    { YAMD_CMD_JUMP_TO_SELECTION, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_J },
#if !defined(__APPLE__)
    /* docs/03 §3.8.1 lists view zoom on Windows/Linux and macOS 触控板 only. */
    { YAMD_CMD_ZOOM_RESET, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_0 },
    { YAMD_CMD_ZOOM_IN, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_EQUAL },
    { YAMD_CMD_ZOOM_OUT, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT,
      YAMD_HOTKEY_KEY_MINUS },
#endif
};

/* Secondary default combinations: Redo also answers to Ctrl+Y. Aliases are
 * dropped when the user rebinds that command, so the old key stops working. */
static const struct {
    yamd_command cmd;
    int mods;
    yamd_hotkey_key key;
} k_aliases[] = {
    { YAMD_CMD_REDO, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_Y },
    { YAMD_CMD_COPY, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_C }
};

void yamd_keymap_init(yamd_keymap *keymap) {
    size_t i;
    if (!keymap) return;
    memset(keymap, 0, sizeof *keymap);
    for (i = 0; i < sizeof k_defaults / sizeof k_defaults[0]; i++) {
        int cmd = (int)k_defaults[i].cmd;
        keymap->binding[cmd].mods = k_defaults[i].mods;
        keymap->binding[cmd].key = k_defaults[i].key;
        keymap->known[cmd] = 1;
    }
}

int yamd_keymap_default_binding(yamd_command cmd, yamd_hotkey *out) {
    size_t i;
    for (i = 0; i < sizeof k_defaults / sizeof k_defaults[0]; i++) {
        if (k_defaults[i].cmd != cmd) continue;
        if (out) {
            out->mods = k_defaults[i].mods;
            out->key = k_defaults[i].key;
        }
        return 1;
    }
    return 0;
}

static int km_parse_key(const char *text, size_t len, yamd_hotkey_key *out) {
    int k;
    if (len == 0) return 0;
    if (len == 1) {
        char c = text[0];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        for (k = 1; k < (int)YAMD_HOTKEY_KEY_COUNT; k++) {
            if (k_key_names[k] && k_key_names[k][0] == c && k_key_names[k][1] == '\0') {
                *out = (yamd_hotkey_key)k;
                return 1;
            }
        }
        return 0;
    }
    for (k = 1; k < (int)YAMD_HOTKEY_KEY_COUNT; k++) {
        if (k_key_names[k] && km_ci_equal(k_key_names[k], strlen(k_key_names[k]), text, len)) {
            *out = (yamd_hotkey_key)k;
            return 1;
        }
    }
    if (km_ci_equal(text, len, "return", 6)) {
        *out = YAMD_HOTKEY_KEY_ENTER;
        return 1;
    }
    if (km_ci_equal(text, len, "escape", 6)) {
        *out = YAMD_HOTKEY_KEY_ESCAPE;
        return 1;
    }
    if (km_ci_equal(text, len, "del", 3)) {
        *out = YAMD_HOTKEY_KEY_DELETE;
        return 1;
    }
    if (km_ci_equal(text, len, "pageup", 6)) {
        *out = YAMD_HOTKEY_KEY_PAGE_UP;
        return 1;
    }
    if (km_ci_equal(text, len, "pagedown", 8)) {
        *out = YAMD_HOTKEY_KEY_PAGE_DOWN;
        return 1;
    }
    if (km_ci_equal(text, len, "arrowleft", 9)) {
        *out = YAMD_HOTKEY_KEY_LEFT;
        return 1;
    }
    if (km_ci_equal(text, len, "arrowright", 10)) {
        *out = YAMD_HOTKEY_KEY_RIGHT;
        return 1;
    }
    if (km_ci_equal(text, len, "arrowup", 7)) {
        *out = YAMD_HOTKEY_KEY_UP;
        return 1;
    }
    if (km_ci_equal(text, len, "arrowdown", 9)) {
        *out = YAMD_HOTKEY_KEY_DOWN;
        return 1;
    }
    return 0;
}

int yamd_keymap_parse_combo(const char *text, yamd_hotkey *out) {
    char buf[160];
    size_t len, start = 0, end, i;
    int mods = 0, have_key = 0;
    yamd_hotkey_key key = YAMD_HOTKEY_KEY_NONE;

    if (!text || !out) return 0;
    len = strlen(text);
    while (len > 0 && (text[len - 1] == ' ' || text[len - 1] == '\t')) len--;
    while (len > 0 && (*text == ' ' || *text == '\t')) {
        text++;
        len--;
    }
    if (len == 0) {
        out->mods = 0;
        out->key = YAMD_HOTKEY_KEY_NONE;
        return 1;
    }
    if (len >= sizeof buf) return 0;
    memcpy(buf, text, len);
    buf[len] = '\0';

    for (;;) {
        size_t ts, te;
        for (end = start; end < len && buf[end] != '+'; end++) {}
        ts = start;
        te = end;
        while (ts < te && (buf[ts] == ' ' || buf[ts] == '\t')) ts++;
        while (te > ts && (buf[te - 1] == ' ' || buf[te - 1] == '\t')) te--;
        if (te == ts) return 0;
        {
            const char *tok = buf + ts;
            size_t tlen = te - ts;
            int is_mod = 1;
            if (km_ci_equal(tok, tlen, "ctrl", 4) || km_ci_equal(tok, tlen, "primary", 7) ||
                km_ci_equal(tok, tlen, "cmd", 3) || km_ci_equal(tok, tlen, "mod", 3))
                mods |= YAMD_HOTKEY_MOD_PRIMARY;
            else if (km_ci_equal(tok, tlen, "control", 7))
                mods |= YAMD_HOTKEY_MOD_CTRL;
            else if (km_ci_equal(tok, tlen, "alt", 3) || km_ci_equal(tok, tlen, "opt", 3) ||
                     km_ci_equal(tok, tlen, "option", 6))
                mods |= YAMD_HOTKEY_MOD_ALT;
            else if (km_ci_equal(tok, tlen, "shift", 5))
                mods |= YAMD_HOTKEY_MOD_SHIFT;
            else if (km_ci_equal(tok, tlen, "win", 3) || km_ci_equal(tok, tlen, "super", 5) ||
                     km_ci_equal(tok, tlen, "meta", 4))
                mods |= YAMD_HOTKEY_MOD_SUPER;
            else
                is_mod = 0;
            if (!is_mod) {
                if (have_key) return 0;
                if (!km_parse_key(tok, tlen, &key)) return 0;
                have_key = 1;
            } else if (have_key) {
                return 0;
            }
        }
        if (end >= len) break;
        start = end + 1;
        if (start >= len) return 0;
        if (buf[end] == '+') {
            /* A trailing '+' (start == len) was rejected above; a run of
             * separators also yields an empty token on the next round. */
        }
    }
    if (!have_key || key == YAMD_HOTKEY_KEY_NONE) return 0;
    if (mods == 0 && !(key >= YAMD_HOTKEY_KEY_F1 && key <= YAMD_HOTKEY_KEY_F12)) return 0;
    out->mods = mods;
    out->key = key;
    (void)i;
    return 1;
}

int yamd_keymap_format_combo(yamd_hotkey hotkey, char *out, size_t cap) {
    char tmp[160];
    size_t at = 0;
    int first = 1;
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    if (hotkey.key == YAMD_HOTKEY_KEY_NONE) return 1;
    if ((unsigned)hotkey.key >= (unsigned)YAMD_HOTKEY_KEY_COUNT) return 0;
    if (hotkey.mods & YAMD_HOTKEY_MOD_PRIMARY) {
        at += (size_t)snprintf(tmp + at, sizeof tmp - at, "%sCtrl", first ? "" : "+");
        first = 0;
    }
    if (hotkey.mods & YAMD_HOTKEY_MOD_CTRL) {
#if defined(__APPLE__)
        at += (size_t)snprintf(tmp + at, sizeof tmp - at, "%sControl", first ? "" : "+");
#else
        if (first || !(hotkey.mods & YAMD_HOTKEY_MOD_PRIMARY))
            at += (size_t)snprintf(tmp + at, sizeof tmp - at, "%sCtrl", first ? "" : "+");
#endif
        first = 0;
    }
    if (hotkey.mods & YAMD_HOTKEY_MOD_ALT) {
        at += (size_t)snprintf(tmp + at, sizeof tmp - at, "%sAlt", first ? "" : "+");
        first = 0;
    }
    if (hotkey.mods & YAMD_HOTKEY_MOD_SHIFT) {
        at += (size_t)snprintf(tmp + at, sizeof tmp - at, "%sShift", first ? "" : "+");
        first = 0;
    }
    if (hotkey.mods & YAMD_HOTKEY_MOD_SUPER) {
        at += (size_t)snprintf(tmp + at, sizeof tmp - at, "%sSuper", first ? "" : "+");
        first = 0;
    }
    {
        const char *kn = k_key_names[hotkey.key];
        size_t kl = strlen(kn);
        if (at + kl + 2 > sizeof tmp) return 0;
        if (!first) tmp[at++] = '+';
        memcpy(tmp + at, kn, kl);
        at += kl;
        tmp[at] = '\0';
    }
    if (at + 1 > cap) return 0;
    memcpy(out, tmp, at + 1);
    return 1;
}

/* ---- the tiny JSON-with-comments reader (same dialect as config.jsonc) --- */

typedef struct km_json {
    const char *s;
    size_t len, at;
} km_json;

static void kmj_skip(km_json *j) {
    for (;;) {
        while (j->at < j->len &&
               (j->s[j->at] == ' ' || j->s[j->at] == '\t' || j->s[j->at] == '\r' ||
                j->s[j->at] == '\n'))
            j->at++;
        if (j->at + 1 < j->len && j->s[j->at] == '/' && j->s[j->at + 1] == '/') {
            j->at += 2;
            while (j->at < j->len && j->s[j->at] != '\n') j->at++;
            continue;
        }
        if (j->at + 1 < j->len && j->s[j->at] == '/' && j->s[j->at + 1] == '*') {
            j->at += 2;
            while (j->at + 1 < j->len && !(j->s[j->at] == '*' && j->s[j->at + 1] == '/'))
                j->at++;
            if (j->at + 1 < j->len) j->at += 2;
            else j->at = j->len;
            continue;
        }
        break;
    }
}

static int kmj_string(km_json *j, char *out, size_t cap, size_t *out_len) {
    size_t at = 0;
    if (j->at >= j->len || j->s[j->at] != '"') return 0;
    j->at++;
    while (j->at < j->len) {
        unsigned char c = (unsigned char)j->s[j->at++];
        if (c == '"') {
            if (out) {
                if (at >= cap) return 0;
                out[at] = '\0';
            }
            if (out_len) *out_len = at;
            return 1;
        }
        if (c < 0x20) return 0;
        if (c == '\\') {
            unsigned char esc;
            if (j->at >= j->len) return 0;
            esc = (unsigned char)j->s[j->at++];
            switch (esc) {
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'u': {
                int k;
                if (j->at + 4 > j->len) return 0;
                for (k = 0; k < 4; k++) {
                    unsigned char h = (unsigned char)j->s[j->at + (size_t)k];
                    if (!isxdigit(h)) return 0;
                }
                j->at += 4;
                c = '?';
                break;
            }
            default: return 0;
            }
        }
        if (out) {
            if (at + 1 >= cap) return 0;
            out[at++] = (char)c;
        }
    }
    return 0;
}

static int kmj_skip_value(km_json *j);

static int kmj_skip_container(km_json *j, char open, char close) {
    j->at++;
    kmj_skip(j);
    if (j->at < j->len && j->s[j->at] == close) {
        j->at++;
        return 1;
    }
    for (;;) {
        kmj_skip(j);
        if (open == '{') {
            if (!kmj_string(j, NULL, 0, NULL)) return 0;
            kmj_skip(j);
            if (j->at >= j->len || j->s[j->at] != ':') return 0;
            j->at++;
            kmj_skip(j);
        }
        if (!kmj_skip_value(j)) return 0;
        kmj_skip(j);
        if (j->at < j->len && j->s[j->at] == ',') {
            j->at++;
            kmj_skip(j);
            if (j->at < j->len && j->s[j->at] == close) {
                j->at++;
                return 1;
            }
            continue;
        }
        if (j->at < j->len && j->s[j->at] == close) {
            j->at++;
            return 1;
        }
        return 0;
    }
}

static int kmj_skip_value(km_json *j) {
    kmj_skip(j);
    if (j->at >= j->len) return 0;
    if (j->s[j->at] == '"') return kmj_string(j, NULL, 0, NULL);
    if (j->s[j->at] == '{') return kmj_skip_container(j, '{', '}');
    if (j->s[j->at] == '[') return kmj_skip_container(j, '[', ']');
    if (j->at + 4 <= j->len && strncmp(j->s + j->at, "true", 4) == 0) {
        j->at += 4;
        return 1;
    }
    if (j->at + 5 <= j->len && strncmp(j->s + j->at, "false", 5) == 0) {
        j->at += 5;
        return 1;
    }
    if (j->at + 4 <= j->len && strncmp(j->s + j->at, "null", 4) == 0) {
        j->at += 4;
        return 1;
    }
    {
        size_t start = j->at;
        if (j->s[j->at] == '-') j->at++;
        while (j->at < j->len &&
               (isdigit((unsigned char)j->s[j->at]) || j->s[j->at] == '.' ||
                j->s[j->at] == 'e' || j->s[j->at] == 'E' || j->s[j->at] == '+' ||
                j->s[j->at] == '-'))
            j->at++;
        return j->at > start;
    }
}

int yamd_keymap_load_text(yamd_keymap *keymap, const char *text, size_t len) {
    yamd_keymap tmp;
    km_json j;

    if (!keymap || !text) return 0;
    tmp = *keymap;
    j.s = text;
    j.len = len;
    j.at = 0;
    kmj_skip(&j);
    if (j.at >= j.len || j.s[j.at] != '{') return 0;
    j.at++;
    for (;;) {
        char key[128], value[160];
        size_t key_len = 0, value_len = 0;
        kmj_skip(&j);
        if (j.at < j.len && j.s[j.at] == '}') {
            j.at++;
            break;
        }
        if (!kmj_string(&j, key, sizeof key, &key_len)) return 0;
        kmj_skip(&j);
        if (j.at >= j.len || j.s[j.at] != ':') return 0;
        j.at++;
        kmj_skip(&j);
        if (j.at >= j.len) return 0;
        if (j.s[j.at] == 'n' && j.at + 4 <= j.len && strncmp(j.s + j.at, "null", 4) == 0) {
            yamd_command cmd;
            yamd_hotkey none;
            j.at += 4;
            none.mods = 0;
            none.key = YAMD_HOTKEY_KEY_NONE;
            cmd = yamd_cmd_from_name(key);
            if (cmd != YAMD_CMD_NONE) yamd_keymap_set(&tmp, cmd, none);
        } else if (j.s[j.at] == '"') {
            yamd_command cmd;
            yamd_hotkey hotkey;
            if (!kmj_string(&j, value, sizeof value, &value_len)) return 0;
            cmd = yamd_cmd_from_name(key);
            if (cmd != YAMD_CMD_NONE && yamd_keymap_parse_combo(value, &hotkey))
                yamd_keymap_set(&tmp, cmd, hotkey);
        } else {
            if (!kmj_skip_value(&j)) return 0;
        }
        kmj_skip(&j);
        if (j.at < j.len && j.s[j.at] == ',') {
            j.at++;
            continue;
        }
        if (j.at < j.len && j.s[j.at] == '}') {
            j.at++;
            break;
        }
        return 0;
    }
    kmj_skip(&j);
    if (j.at != j.len) return 0;
    *keymap = tmp;
    return 1;
}

static char *km_read_file(const char *path, size_t *len_out) {
    FILE *f;
    long size;
    char *buf;
    size_t got;
    if (len_out) *len_out = 0;
    if (!path || !path[0]) return NULL;
    f = yamd_path_fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size < 0 || size > 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(buf);
        return NULL;
    }
    buf[size] = '\0';
    if (len_out) *len_out = (size_t)size;
    return buf;
}

int yamd_keymap_load_file(yamd_keymap *keymap, const char *path) {
    char *buf;
    size_t len = 0;
    int ok;
    if (!keymap) return 0;
    if (!path || !path[0]) return 0;
    buf = km_read_file(path, &len);
    if (!buf) return 1; /* missing or unreadable: keep the map as it is */
    ok = yamd_keymap_load_text(keymap, buf, len);
    free(buf);
    return ok;
}

static int km_mkdir_one(const char *path) {
#if defined(_WIN32)
    if (yamd_path_mkdir(path) == 0) return 1;
#else
    if (mkdir(path, 0700) == 0) return 1;
#endif
    return errno == EEXIST;
}

static int km_mkdir_p(const char *path) {
    char buf[1024];
    size_t len, i;
    char sep;
    if (!path || !path[0]) return 0;
    len = strlen(path);
    if (len >= sizeof buf) return 0;
    memcpy(buf, path, len + 1);
    while (len > 1 && (buf[len - 1] == '/' || buf[len - 1] == '\\')) buf[--len] = '\0';
    i = 1;
    if (len >= 3 && isalpha((unsigned char)buf[0]) && buf[1] == ':' &&
        (buf[2] == '/' || buf[2] == '\\'))
        i = 3;
    for (; i < len; i++) {
        if (buf[i] != '/' && buf[i] != '\\') continue;
        sep = buf[i];
        buf[i] = '\0';
        if (buf[0] && !km_mkdir_one(buf)) {
            buf[i] = sep;
            return 0;
        }
        buf[i] = sep;
    }
    return km_mkdir_one(buf);
}

static int km_dirname(const char *path, char *out, size_t cap) {
    const char *slash = NULL, *p;
    size_t n;
    if (!path || !out || cap == 0) return 0;
    for (p = path; *p; p++)
        if (*p == '/' || *p == '\\') slash = p;
    if (!slash) {
        snprintf(out, cap, ".");
        return 1;
    }
    n = (size_t)(slash - path);
    if (n == 0) {
        snprintf(out, cap, "/");
        return 1;
    }
    if (n + 1 > cap) return 0;
    memcpy(out, path, n);
    out[n] = '\0';
    return 1;
}

static int km_put_escaped(FILE *f, const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    if (fputc('"', f) == EOF) return 0;
    while (*p) {
        if (*p == '"' || *p == '\\') {
            if (fputc('\\', f) == EOF || fputc(*p, f) == EOF) return 0;
        } else if (*p < 0x20) {
            if (fprintf(f, "\\u%04x", (unsigned)*p) < 0) return 0;
        } else if (fputc(*p, f) == EOF) {
            return 0;
        }
        p++;
    }
    return fputc('"', f) != EOF;
}

int yamd_keymap_save_file(const yamd_keymap *keymap, const char *path) {
    char dir[1024], temp[1200];
    FILE *f;
    int ok, first = 1, cmd;

    if (!keymap || !path || !path[0]) return 0;
    if (!km_dirname(path, dir, sizeof dir) || !dir[0]) return 0;
    if (!km_mkdir_p(dir)) return 0;
    if (snprintf(temp, sizeof temp, "%s.tmp", path) >= (int)sizeof temp) return 0;
    f = yamd_path_fopen(temp, "wb");
    if (!f) return 0;
    ok = fputs("{\n", f) >= 0;
    if (ok)
        ok = fputs("  // Custom key bindings (docs/03 3.8.4): command name -> shortcut; "
                   "\"\" clears it.\n",
                   f) >= 0;
    for (cmd = 1; ok && cmd < (int)YAMD_CMD_COUNT; cmd++) {
        char combo[160];
        const char *name = yamd_cmd_name((yamd_command)cmd);
        if (!keymap->overridden[cmd] || !name) continue;
        if (!yamd_keymap_format_combo(keymap->binding[cmd], combo, sizeof combo)) {
            ok = 0;
            break;
        }
        if (!first && fputs(",\n", f) == EOF) ok = 0;
        first = 0;
        if (ok && fprintf(f, "  \"%s\": ", name) < 0) ok = 0;
        if (ok && !km_put_escaped(f, combo)) ok = 0;
    }
    if (ok) ok = fputs("\n}\n", f) >= 0;
    if (ok) {
        if (fclose(f) != 0) ok = 0;
    } else {
        fclose(f);
    }
    if (!ok) {
        yamd_path_remove(temp);
        return 0;
    }
    yamd_path_remove(path);
    if (yamd_path_replace(temp, path) != 0) {
        yamd_path_remove(temp);
        return 0;
    }
    return 1;
}

int yamd_keymap_path_from_config(const char *config_path, char *out, size_t cap) {
    const char *slash = NULL, *p;
    size_t n;
    if (!config_path || !config_path[0] || !out || cap == 0) return 0;
    for (p = config_path; *p; p++)
        if (*p == '/' || *p == '\\') slash = p;
    if (!slash) {
        if (cap < 20) return 0;
        snprintf(out, cap, "./keybindings.jsonc");
        return 1;
    }
    n = (size_t)(slash - config_path);
    {
        static const char suffix[] = "/keybindings.jsonc";
        if (n + sizeof suffix > cap) return 0;
        if (n == 0) {
            memcpy(out, suffix, sizeof suffix);
            return 1;
        }
        memcpy(out, config_path, n);
        memcpy(out + n, suffix, sizeof suffix);
    }
    return 1;
}

yamd_hotkey yamd_keymap_binding(const yamd_keymap *keymap, yamd_command cmd) {
    yamd_hotkey empty;
    empty.mods = 0;
    empty.key = YAMD_HOTKEY_KEY_NONE;
    if (!keymap || (int)cmd <= 0 || cmd >= YAMD_CMD_COUNT) return empty;
    return keymap->binding[cmd];
}

int yamd_keymap_is_known(const yamd_keymap *keymap, yamd_command cmd) {
    if (!keymap || (int)cmd <= 0 || cmd >= YAMD_CMD_COUNT) return 0;
    return keymap->known[cmd] != 0;
}

void yamd_keymap_set(yamd_keymap *keymap, yamd_command cmd, yamd_hotkey hotkey) {
    if (!keymap || (int)cmd <= 0 || cmd >= YAMD_CMD_COUNT) return;
    if ((unsigned)hotkey.key >= (unsigned)YAMD_HOTKEY_KEY_COUNT) {
        hotkey.key = YAMD_HOTKEY_KEY_NONE;
        hotkey.mods = 0;
    }
    if (hotkey.key == YAMD_HOTKEY_KEY_NONE) hotkey.mods = 0;
    keymap->binding[cmd] = hotkey;
    keymap->known[cmd] = 1;
    keymap->overridden[cmd] = 1;
}

int yamd_keymap_command_hotkeys(const yamd_keymap *keymap, yamd_command cmd,
                                yamd_hotkey out[2]) {
    int count = 0;
    size_t i;
    if (!keymap || !out || (int)cmd <= 0 || cmd >= YAMD_CMD_COUNT) return 0;
    if (keymap->known[cmd] && keymap->binding[cmd].key != YAMD_HOTKEY_KEY_NONE)
        out[count++] = keymap->binding[cmd];
    if (keymap->overridden[cmd]) return count;
    for (i = 0; i < sizeof k_aliases / sizeof k_aliases[0]; i++) {
        if (k_aliases[i].cmd != cmd) continue;
        if (count < 2) {
            int dup = 0, k;
            for (k = 0; k < count; k++)
                if (out[k].mods == k_aliases[i].mods && out[k].key == k_aliases[i].key)
                    dup = 1;
            if (!dup) {
                out[count].mods = k_aliases[i].mods;
                out[count].key = k_aliases[i].key;
                count++;
            }
        }
    }
    return count;
}

static int km_command_uses(const yamd_keymap *keymap, yamd_command cmd, yamd_hotkey hotkey) {
    yamd_hotkey list[2];
    int n = yamd_keymap_command_hotkeys(keymap, cmd, list), i;
    for (i = 0; i < n; i++)
        if (list[i].mods == hotkey.mods && list[i].key == hotkey.key) return 1;
    return 0;
}

int yamd_keymap_has_hotkey(const yamd_keymap *keymap, yamd_hotkey hotkey) {
    if (!keymap || hotkey.key == YAMD_HOTKEY_KEY_NONE) return 0;
    return yamd_keymap_lookup(keymap, hotkey) != YAMD_CMD_NONE;
}

yamd_command yamd_keymap_lookup(const yamd_keymap *keymap, yamd_hotkey hotkey) {
    int cmd;
    if (!keymap || hotkey.key == YAMD_HOTKEY_KEY_NONE) return YAMD_CMD_NONE;
    for (cmd = 1; cmd < (int)YAMD_CMD_COUNT; cmd++)
        if (km_command_uses(keymap, (yamd_command)cmd, hotkey)) return (yamd_command)cmd;
    return YAMD_CMD_NONE;
}

yamd_command yamd_keymap_conflict_partner(const yamd_keymap *keymap, yamd_command cmd) {
    yamd_hotkey list[2];
    int n, i, other;
    if (!keymap || (int)cmd <= 0 || cmd >= YAMD_CMD_COUNT) return YAMD_CMD_NONE;
    n = yamd_keymap_command_hotkeys(keymap, cmd, list);
    for (i = 0; i < n; i++) {
        for (other = 1; other < (int)YAMD_CMD_COUNT; other++) {
            if (other == (int)cmd) continue;
            if (km_command_uses(keymap, (yamd_command)other, list[i]))
                return (yamd_command)other;
        }
    }
    return YAMD_CMD_NONE;
}

int yamd_keymap_conflict_count(const yamd_keymap *keymap) {
    int cmd, count = 0;
    if (!keymap) return 0;
    for (cmd = 1; cmd < (int)YAMD_CMD_COUNT; cmd++)
        if (yamd_keymap_conflict_partner(keymap, (yamd_command)cmd) != YAMD_CMD_NONE) count++;
    return count;
}
