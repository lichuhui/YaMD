/* Custom key bindings (FR-CMD-002, docs/03 §3.8.4, docs/04 §4.11.3).
 *
 * The window's default accelerators live here as data, so that a user file
 * `keybindings.jsonc` (beside config.jsonc) can override any of them without
 * touching the shell. The file is a JSON-with-comments object mapping a
 * command's stable kebab-case name (`yamd_cmd_name`: "save", "bold",
 * "heading-1") to a combination string ("Ctrl+Shift+K") or "" / null to
 * clear the binding:
 *
 *   {
 *     "save": "Ctrl+Alt+S",
 *     "undo": ""
 *   }
 *
 * Unknown command names, unknown keys and malformed combinations are ignored
 * individually (the default stays), and a malformed file leaves the map
 * unchanged. Two commands bound to the same combination are both kept and
 * reported by `yamd_keymap_conflict_partner` (TC-CMD-004); the preferences
 * Shortcuts page marks them, and dispatch picks the first command id.
 *
 * The keymap itself knows nothing about CUI: its modifier and key enums are
 * YaMD's own and the shell adapter translates them. `Primary` ("Ctrl" in the
 * file, the command labels and the tests) is Command on macOS and Ctrl
 * elsewhere; `Control` addresses the real Control key separately. */
#ifndef YAMD_SERVICE_KEYMAP_H
#define YAMD_SERVICE_KEYMAP_H

#include "core/cmd.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum yamd_hotkey_mod {
    YAMD_HOTKEY_MOD_SHIFT = 1 << 0,
    YAMD_HOTKEY_MOD_CTRL = 1 << 1,    /* the real Control key, distinct on macOS */
    YAMD_HOTKEY_MOD_ALT = 1 << 2,
    YAMD_HOTKEY_MOD_SUPER = 1 << 3,   /* Command on macOS, Windows key elsewhere */
    YAMD_HOTKEY_MOD_PRIMARY = 1 << 4  /* Command on macOS, Control elsewhere */
} yamd_hotkey_mod;

typedef enum yamd_hotkey_key {
    YAMD_HOTKEY_KEY_NONE = 0,
    YAMD_HOTKEY_KEY_TAB,
    YAMD_HOTKEY_KEY_ENTER,
    YAMD_HOTKEY_KEY_ESCAPE,
    YAMD_HOTKEY_KEY_BACKSPACE,
    YAMD_HOTKEY_KEY_DELETE,
    YAMD_HOTKEY_KEY_SPACE,
    YAMD_HOTKEY_KEY_LEFT,
    YAMD_HOTKEY_KEY_RIGHT,
    YAMD_HOTKEY_KEY_UP,
    YAMD_HOTKEY_KEY_DOWN,
    YAMD_HOTKEY_KEY_HOME,
    YAMD_HOTKEY_KEY_END,
    YAMD_HOTKEY_KEY_PAGE_UP,
    YAMD_HOTKEY_KEY_PAGE_DOWN,
    YAMD_HOTKEY_KEY_A,
    YAMD_HOTKEY_KEY_B,
    YAMD_HOTKEY_KEY_C,
    YAMD_HOTKEY_KEY_D,
    YAMD_HOTKEY_KEY_E,
    YAMD_HOTKEY_KEY_F,
    YAMD_HOTKEY_KEY_G,
    YAMD_HOTKEY_KEY_H,
    YAMD_HOTKEY_KEY_I,
    YAMD_HOTKEY_KEY_J,
    YAMD_HOTKEY_KEY_K,
    YAMD_HOTKEY_KEY_L,
    YAMD_HOTKEY_KEY_M,
    YAMD_HOTKEY_KEY_N,
    YAMD_HOTKEY_KEY_O,
    YAMD_HOTKEY_KEY_P,
    YAMD_HOTKEY_KEY_Q,
    YAMD_HOTKEY_KEY_R,
    YAMD_HOTKEY_KEY_S,
    YAMD_HOTKEY_KEY_T,
    YAMD_HOTKEY_KEY_U,
    YAMD_HOTKEY_KEY_V,
    YAMD_HOTKEY_KEY_W,
    YAMD_HOTKEY_KEY_X,
    YAMD_HOTKEY_KEY_Y,
    YAMD_HOTKEY_KEY_Z,
    YAMD_HOTKEY_KEY_0,
    YAMD_HOTKEY_KEY_1,
    YAMD_HOTKEY_KEY_2,
    YAMD_HOTKEY_KEY_3,
    YAMD_HOTKEY_KEY_4,
    YAMD_HOTKEY_KEY_5,
    YAMD_HOTKEY_KEY_6,
    YAMD_HOTKEY_KEY_7,
    YAMD_HOTKEY_KEY_8,
    YAMD_HOTKEY_KEY_9,
    YAMD_HOTKEY_KEY_MINUS,
    YAMD_HOTKEY_KEY_EQUAL,
    YAMD_HOTKEY_KEY_COMMA,
    YAMD_HOTKEY_KEY_PERIOD,
    YAMD_HOTKEY_KEY_SLASH,
    YAMD_HOTKEY_KEY_F1,
    YAMD_HOTKEY_KEY_F2,
    YAMD_HOTKEY_KEY_F3,
    YAMD_HOTKEY_KEY_F4,
    YAMD_HOTKEY_KEY_F5,
    YAMD_HOTKEY_KEY_F6,
    YAMD_HOTKEY_KEY_F7,
    YAMD_HOTKEY_KEY_F8,
    YAMD_HOTKEY_KEY_F9,
    YAMD_HOTKEY_KEY_F10,
    YAMD_HOTKEY_KEY_F11,
    YAMD_HOTKEY_KEY_F12,
    YAMD_HOTKEY_KEY_LEFT_BRACKET,
    YAMD_HOTKEY_KEY_RIGHT_BRACKET,
    YAMD_HOTKEY_KEY_SEMICOLON,
    YAMD_HOTKEY_KEY_APOSTROPHE,
    YAMD_HOTKEY_KEY_BACKSLASH,
    YAMD_HOTKEY_KEY_GRAVE,
    YAMD_HOTKEY_KEY_COUNT
} yamd_hotkey_key;

typedef struct yamd_hotkey {
    int mods;          /* YAMD_HOTKEY_MOD_* bits */
    yamd_hotkey_key key; /* YAMD_HOTKEY_KEY_NONE clears the binding */
} yamd_hotkey;

/* One slot per command id. `binding` holds the active combination (NONE when
 * unbound), `known` marks commands this module manages (default-bound or set
 * by the user), and `overridden` marks rows the user changed, which are the
 * ones written back to keybindings.jsonc. */
typedef struct yamd_keymap {
    yamd_hotkey binding[YAMD_CMD_COUNT];
    unsigned char known[YAMD_CMD_COUNT];
    unsigned char overridden[YAMD_CMD_COUNT];
} yamd_keymap;

/* Installs the built-in default bindings (TC-CMD-005). */
void yamd_keymap_init(yamd_keymap *keymap);

/* 1 when a command has a built-in default binding, written to `*out`. */
int yamd_keymap_default_binding(yamd_command cmd, yamd_hotkey *out);

/* Parses a combination string ("Ctrl+Shift+K", "Alt+Up", "F8"; empty or
 * whitespace clears the binding). Case-insensitive on modifiers and key
 * names; a key without a modifier is accepted only for F1..F12. Returns 1 on
 * success (including the empty unbind form), 0 when invalid. */
int yamd_keymap_parse_combo(const char *text, yamd_hotkey *out);

/* Formats a combination in the canonical display form ("Ctrl+Shift+K"), or
 * "" when unbound. Returns 1 on success, 0 when `cap` is too small. */
int yamd_keymap_format_combo(yamd_hotkey hotkey, char *out, size_t cap);

/* Parses a keybindings.jsonc object and applies its entries on top of the
 * map. Entries are applied atomically: malformed JSON returns 0 and leaves
 * the map untouched; individual unknown names or invalid combinations are
 * ignored. Returns 1 when the text was a valid object. */
int yamd_keymap_load_text(yamd_keymap *keymap, const char *text, size_t len);

/* Reads `path` and applies it. A missing or unreadable file returns 1 with
 * the map unchanged (same convention as config.jsonc); a malformed file
 * returns 0 with the map unchanged. */
int yamd_keymap_load_file(yamd_keymap *keymap, const char *path);

/* Writes the rows the user overrode (and only those) as a keybindings.jsonc
 * object; cleared bindings are written as "". Returns 1 on success. */
int yamd_keymap_save_file(const yamd_keymap *keymap, const char *path);

/* Derives `<config dir>/keybindings.jsonc` from a config.jsonc path. Returns
 * 1 on success. */
int yamd_keymap_path_from_config(const char *config_path, char *out, size_t cap);

/* The active binding of a command (key == NONE when unbound or unknown). */
yamd_hotkey yamd_keymap_binding(const yamd_keymap *keymap, yamd_command cmd);

/* Is this command managed by the keymap (has a default or was set)? A false
 * answer means the command table's printed shortcut label is still the only
 * description of it. */
int yamd_keymap_is_known(const yamd_keymap *keymap, yamd_command cmd);

/* Sets (or clears, with key == NONE) a command's binding and marks it as a
 * user override so Save writes it back. */
void yamd_keymap_set(yamd_keymap *keymap, yamd_command cmd, yamd_hotkey hotkey);

/* The hotkeys a command answers to: its active binding plus, for a command
 * the user has not overridden, its built-in aliases (Redo answers to both
 * Ctrl+Shift+Z and Ctrl+Y). Returns the number written (0..2). */
int yamd_keymap_command_hotkeys(const yamd_keymap *keymap, yamd_command cmd,
                                yamd_hotkey out[2]);

/* Does any command answer to this combination? Used by the shell's key
 * capture filter to leave accelerators to CUI. */
int yamd_keymap_has_hotkey(const yamd_keymap *keymap, yamd_hotkey hotkey);

/* The first command answering to `hotkey` in command-id order, or
 * YAMD_CMD_NONE. */
yamd_command yamd_keymap_lookup(const yamd_keymap *keymap, yamd_hotkey hotkey);

/* Another command bound to the same combination as `cmd`, or YAMD_CMD_NONE
 * when `cmd` is unbound or conflict-free. Both conflicting commands report
 * each other (TC-CMD-004). */
yamd_command yamd_keymap_conflict_partner(const yamd_keymap *keymap, yamd_command cmd);

/* Number of commands that share their combination with at least one other
 * command (0 when there are no conflicts; 2 for one conflicting pair). */
int yamd_keymap_conflict_count(const yamd_keymap *keymap);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_SERVICE_KEYMAP_H */
