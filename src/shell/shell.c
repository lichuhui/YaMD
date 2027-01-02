#include "shell/shell.h"
#include "core/slash_menu.h"
#include "service/backlink_index.h"
#include "shell/yamd_logo.inc"
#include "service/i18n.h"
#include "service/image.h"
#include "service/image_export.h"
#include "service/image_manage.h"
#include "service/image_svg.h"
#include "service/search.h"
#include "service/settings.h"
#include "service/spell.h"
#include "service/task.h"
#include "service/workspace.h"
#include "core/cmd.h"
#include "core/text_util.h"
#include "support/clock.h"
#include "core/md.h"
#include "core/model.h"
#include "core/render.h"
#include "core/syntax.h"
#include "core/table.h"
#include "core/text_util.h"
#include "core/version.h"

#include <cui/cui.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* CUI's component macros take the options as a variadic `...`, and its
 * CUI__OPTS helper expands a call that omits it to an initializer with a trailing
 * comma. Clang treats an omitted variadic argument as a C23 extension and, with
 * the -Wpedantic this project compiles with (docs/05 §5.9 NFR-MAINT-006),
 * -Werror turns it into a build failure on the Linux Clang job. GCC accepts it
 * silently, which is why it only appeared on CI.
 *
 * So the options-carrying macros are called here through their _ex forms with
 * NULL for "no options" whenever the options would otherwise be empty. Where an
 * option is present the macro is kept, because it is then a plain variadic call
 * and not the extension. The convention is worth keeping: a CUI upgrade that
 * adds an option to one of these calls should keep using the _ex form. */

struct yamd_outline_cache;
struct yamd_search_panel;
struct yamd_quick_index;
static void shell_outline_free(yamd_shell *shell);
static void shell_search_panel_free(yamd_shell *shell);
static void shell_quick_index_free(yamd_shell *shell);
static void shell_tasks_poll(yamd_shell *shell);
static void shell_tasks_shutdown(yamd_shell *shell);
static void shell_search_work(void *user);
static void shell_quick_work(void *user);
static void shell_outline_work(void *user);
static struct yamd_shell_job *shell_job_new(int kind);
static void shell_job_free(struct yamd_shell_job *job);
static void quick_index_destroy(struct yamd_quick_index *qi);

struct yamd_shell_job {
    int kind; /* 1 search, 2 quick-open index, 3 outline rebuild */
    volatile int cancelled;
    char root[1024];
    char query[256];
    int case_sensitive;
    int whole_word;
    yamd_search_results results;
    struct yamd_quick_index *qi;
    /* kind 3: a snapshot of the document text and the revision it came from;
     * the worker parses it on its own tree and returns a fresh outline cache. */
    char *text;
    size_t text_len;
    unsigned tab_id;
    unsigned revision;
    struct yamd_outline_cache *outline;
};

/* The caret, drawn into the pixels the blocks were painted into. Two points
 * wide at the run's height, in the text colour: a shape the theme decides the
 * colour of, not a literal.
 *
 * A block that carries no box (it is outside the index's kept range) draws no
 * caret: the block is a number at that moment, and painting a caret at a
 * guessed position is worse than painting none - the next frame, after the
 * follow, has the real one. */
/* The selected picture's four corner handles. Coordinates are canvas-local
 * viewport points, so no origin_y subtraction: the rect came from the view's
 * hit test at the same scroll offset the paint is using. */
static void paint_image_handles(yamd_shell *shell, yamd_canvas *canvas, double scale) {
    double l = 0.0, t = 0.0, w = 0.0, h = 0.0, s;
    yamd_rgba ink;
    int i;
    if (!shell->image_selected) return;
    if (!yamd_doc_view_image_rect(&shell->view, shell->image_sel_start, shell->image_sel_end, &l,
                                  &t, &w, &h)) {
        shell->image_selected = 0;
        return;
    }
    s = 7.0 * scale;
    ink = yamd_theme_color(&shell->view.theme, YAMD_THEME_SELECTION_BACKGROUND);
    for (i = 0; i < 4; i++) {
        double cx = (i & 1) ? l + w : l;
        double cy = (i & 2) ? t + h : t;
        yamd_canvas_fill(canvas, cx * scale - s * 0.5, cy * scale - s * 0.5, s, s, ink);
    }
}

static void paint_caret(void *user, yamd_canvas *canvas, double scale, double origin_y) {
    yamd_shell *shell = (yamd_shell *)user;
    double x = 0.0, y = 0.0, h = 0.0;
    yamd_rgba ink;

    if (!shell || !canvas) return;
    paint_image_handles(shell, canvas, scale);
    ink = yamd_theme_color(&shell->view.theme, YAMD_THEME_TEXT);
    /* FR-WYS-024: every non-primary cursor is always visible (only the primary
     * blinks), and the Alt+drag preview is painted on top while dragging. */
    if (shell->frame_doc) {
        const yamd_caret_set *cs = &shell->frame_doc->cursors;
        size_t i;
        for (i = 1; i < cs->count; i++) {
            if (yamd_doc_view_caret(&shell->view, cs->items[i].caret, &x, &y, &h) != 0) continue;
            if (y < origin_y || y >= origin_y + shell->view.height) continue;
            yamd_canvas_fill(canvas, x * scale, (y - origin_y) * scale, 2.0 * scale, h * scale, ink);
        }
    }
    if (shell->alt_drag_active && shell->alt_drag_valid) {
        size_t i;
        for (i = 0; i < shell->alt_drag_preview.count; i++) {
            if (yamd_doc_view_caret(&shell->view, shell->alt_drag_preview.items[i].caret, &x, &y,
                                    &h) != 0)
                continue;
            if (y < origin_y || y >= origin_y + shell->view.height) continue;
            yamd_canvas_fill(canvas, x * scale, (y - origin_y) * scale, 2.0 * scale, h * scale, ink);
        }
    }
    if (!shell->caret_blink_on) return;
    if (yamd_doc_view_caret(&shell->view, shell->view.caret, &x, &y, &h) != 0) return;
    /* Off screen above: not drawn. The canvas would clip the bar to the sliver
     * that reaches past the edge - the same dot the source view's caret became
     * when the wheel had scrolled its line away. */
    if (y < origin_y || y >= origin_y + shell->view.height) return;
    yamd_canvas_fill(canvas, x * scale, (y - origin_y) * scale, 2.0 * scale, h * scale, ink);
}

/* ---- keymap adapter (FR-CMD-002): CUI's keys/mods <-> service/keymap ---- */

static yamd_hotkey_key shell_hotkey_key_from_cui(cui_key key) {
    switch (key) {
    case CUI_KEY_TAB: return YAMD_HOTKEY_KEY_TAB;
    case CUI_KEY_ENTER: return YAMD_HOTKEY_KEY_ENTER;
    case CUI_KEY_ESCAPE: return YAMD_HOTKEY_KEY_ESCAPE;
    case CUI_KEY_BACKSPACE: return YAMD_HOTKEY_KEY_BACKSPACE;
    case CUI_KEY_DELETE: return YAMD_HOTKEY_KEY_DELETE;
    case CUI_KEY_SPACE: return YAMD_HOTKEY_KEY_SPACE;
    case CUI_KEY_LEFT: return YAMD_HOTKEY_KEY_LEFT;
    case CUI_KEY_RIGHT: return YAMD_HOTKEY_KEY_RIGHT;
    case CUI_KEY_UP: return YAMD_HOTKEY_KEY_UP;
    case CUI_KEY_DOWN: return YAMD_HOTKEY_KEY_DOWN;
    case CUI_KEY_HOME: return YAMD_HOTKEY_KEY_HOME;
    case CUI_KEY_END: return YAMD_HOTKEY_KEY_END;
    case CUI_KEY_PAGE_UP: return YAMD_HOTKEY_KEY_PAGE_UP;
    case CUI_KEY_PAGE_DOWN: return YAMD_HOTKEY_KEY_PAGE_DOWN;
    case CUI_KEY_A: return YAMD_HOTKEY_KEY_A;
    case CUI_KEY_B: return YAMD_HOTKEY_KEY_B;
    case CUI_KEY_C: return YAMD_HOTKEY_KEY_C;
    case CUI_KEY_D: return YAMD_HOTKEY_KEY_D;
    case CUI_KEY_E: return YAMD_HOTKEY_KEY_E;
    case CUI_KEY_F: return YAMD_HOTKEY_KEY_F;
    case CUI_KEY_G: return YAMD_HOTKEY_KEY_G;
    case CUI_KEY_H: return YAMD_HOTKEY_KEY_H;
    case CUI_KEY_I: return YAMD_HOTKEY_KEY_I;
    case CUI_KEY_J: return YAMD_HOTKEY_KEY_J;
    case CUI_KEY_K: return YAMD_HOTKEY_KEY_K;
    case CUI_KEY_L: return YAMD_HOTKEY_KEY_L;
    case CUI_KEY_M: return YAMD_HOTKEY_KEY_M;
    case CUI_KEY_N: return YAMD_HOTKEY_KEY_N;
    case CUI_KEY_O: return YAMD_HOTKEY_KEY_O;
    case CUI_KEY_P: return YAMD_HOTKEY_KEY_P;
    case CUI_KEY_Q: return YAMD_HOTKEY_KEY_Q;
    case CUI_KEY_R: return YAMD_HOTKEY_KEY_R;
    case CUI_KEY_S: return YAMD_HOTKEY_KEY_S;
    case CUI_KEY_T: return YAMD_HOTKEY_KEY_T;
    case CUI_KEY_U: return YAMD_HOTKEY_KEY_U;
    case CUI_KEY_V: return YAMD_HOTKEY_KEY_V;
    case CUI_KEY_W: return YAMD_HOTKEY_KEY_W;
    case CUI_KEY_X: return YAMD_HOTKEY_KEY_X;
    case CUI_KEY_Y: return YAMD_HOTKEY_KEY_Y;
    case CUI_KEY_Z: return YAMD_HOTKEY_KEY_Z;
    case CUI_KEY_0: return YAMD_HOTKEY_KEY_0;
    case CUI_KEY_1: return YAMD_HOTKEY_KEY_1;
    case CUI_KEY_2: return YAMD_HOTKEY_KEY_2;
    case CUI_KEY_3: return YAMD_HOTKEY_KEY_3;
    case CUI_KEY_4: return YAMD_HOTKEY_KEY_4;
    case CUI_KEY_5: return YAMD_HOTKEY_KEY_5;
    case CUI_KEY_6: return YAMD_HOTKEY_KEY_6;
    case CUI_KEY_7: return YAMD_HOTKEY_KEY_7;
    case CUI_KEY_8: return YAMD_HOTKEY_KEY_8;
    case CUI_KEY_9: return YAMD_HOTKEY_KEY_9;
    case CUI_KEY_MINUS: return YAMD_HOTKEY_KEY_MINUS;
    case CUI_KEY_EQUAL: return YAMD_HOTKEY_KEY_EQUAL;
    case CUI_KEY_COMMA: return YAMD_HOTKEY_KEY_COMMA;
    case CUI_KEY_PERIOD: return YAMD_HOTKEY_KEY_PERIOD;
    case CUI_KEY_SLASH: return YAMD_HOTKEY_KEY_SLASH;
    case CUI_KEY_F1: return YAMD_HOTKEY_KEY_F1;
    case CUI_KEY_F2: return YAMD_HOTKEY_KEY_F2;
    case CUI_KEY_F3: return YAMD_HOTKEY_KEY_F3;
    case CUI_KEY_F4: return YAMD_HOTKEY_KEY_F4;
    case CUI_KEY_F5: return YAMD_HOTKEY_KEY_F5;
    case CUI_KEY_F6: return YAMD_HOTKEY_KEY_F6;
    case CUI_KEY_F7: return YAMD_HOTKEY_KEY_F7;
    case CUI_KEY_F8: return YAMD_HOTKEY_KEY_F8;
    case CUI_KEY_F9: return YAMD_HOTKEY_KEY_F9;
    case CUI_KEY_F10: return YAMD_HOTKEY_KEY_F10;
    case CUI_KEY_F11: return YAMD_HOTKEY_KEY_F11;
    case CUI_KEY_F12: return YAMD_HOTKEY_KEY_F12;
    case CUI_KEY_LEFT_BRACKET: return YAMD_HOTKEY_KEY_LEFT_BRACKET;
    case CUI_KEY_RIGHT_BRACKET: return YAMD_HOTKEY_KEY_RIGHT_BRACKET;
    case CUI_KEY_SEMICOLON: return YAMD_HOTKEY_KEY_SEMICOLON;
    case CUI_KEY_APOSTROPHE: return YAMD_HOTKEY_KEY_APOSTROPHE;
    case CUI_KEY_BACKSLASH: return YAMD_HOTKEY_KEY_BACKSLASH;
    case CUI_KEY_GRAVE: return YAMD_HOTKEY_KEY_GRAVE;
    default: return YAMD_HOTKEY_KEY_NONE;
    }
}

static cui_key shell_cui_key_from_hotkey(yamd_hotkey_key key) {
    switch (key) {
    case YAMD_HOTKEY_KEY_TAB: return CUI_KEY_TAB;
    case YAMD_HOTKEY_KEY_ENTER: return CUI_KEY_ENTER;
    case YAMD_HOTKEY_KEY_ESCAPE: return CUI_KEY_ESCAPE;
    case YAMD_HOTKEY_KEY_BACKSPACE: return CUI_KEY_BACKSPACE;
    case YAMD_HOTKEY_KEY_DELETE: return CUI_KEY_DELETE;
    case YAMD_HOTKEY_KEY_SPACE: return CUI_KEY_SPACE;
    case YAMD_HOTKEY_KEY_LEFT: return CUI_KEY_LEFT;
    case YAMD_HOTKEY_KEY_RIGHT: return CUI_KEY_RIGHT;
    case YAMD_HOTKEY_KEY_UP: return CUI_KEY_UP;
    case YAMD_HOTKEY_KEY_DOWN: return CUI_KEY_DOWN;
    case YAMD_HOTKEY_KEY_HOME: return CUI_KEY_HOME;
    case YAMD_HOTKEY_KEY_END: return CUI_KEY_END;
    case YAMD_HOTKEY_KEY_PAGE_UP: return CUI_KEY_PAGE_UP;
    case YAMD_HOTKEY_KEY_PAGE_DOWN: return CUI_KEY_PAGE_DOWN;
    case YAMD_HOTKEY_KEY_A: return CUI_KEY_A;
    case YAMD_HOTKEY_KEY_B: return CUI_KEY_B;
    case YAMD_HOTKEY_KEY_C: return CUI_KEY_C;
    case YAMD_HOTKEY_KEY_D: return CUI_KEY_D;
    case YAMD_HOTKEY_KEY_E: return CUI_KEY_E;
    case YAMD_HOTKEY_KEY_F: return CUI_KEY_F;
    case YAMD_HOTKEY_KEY_G: return CUI_KEY_G;
    case YAMD_HOTKEY_KEY_H: return CUI_KEY_H;
    case YAMD_HOTKEY_KEY_I: return CUI_KEY_I;
    case YAMD_HOTKEY_KEY_J: return CUI_KEY_J;
    case YAMD_HOTKEY_KEY_K: return CUI_KEY_K;
    case YAMD_HOTKEY_KEY_L: return CUI_KEY_L;
    case YAMD_HOTKEY_KEY_M: return CUI_KEY_M;
    case YAMD_HOTKEY_KEY_N: return CUI_KEY_N;
    case YAMD_HOTKEY_KEY_O: return CUI_KEY_O;
    case YAMD_HOTKEY_KEY_P: return CUI_KEY_P;
    case YAMD_HOTKEY_KEY_Q: return CUI_KEY_Q;
    case YAMD_HOTKEY_KEY_R: return CUI_KEY_R;
    case YAMD_HOTKEY_KEY_S: return CUI_KEY_S;
    case YAMD_HOTKEY_KEY_T: return CUI_KEY_T;
    case YAMD_HOTKEY_KEY_U: return CUI_KEY_U;
    case YAMD_HOTKEY_KEY_V: return CUI_KEY_V;
    case YAMD_HOTKEY_KEY_W: return CUI_KEY_W;
    case YAMD_HOTKEY_KEY_X: return CUI_KEY_X;
    case YAMD_HOTKEY_KEY_Y: return CUI_KEY_Y;
    case YAMD_HOTKEY_KEY_Z: return CUI_KEY_Z;
    case YAMD_HOTKEY_KEY_0: return CUI_KEY_0;
    case YAMD_HOTKEY_KEY_1: return CUI_KEY_1;
    case YAMD_HOTKEY_KEY_2: return CUI_KEY_2;
    case YAMD_HOTKEY_KEY_3: return CUI_KEY_3;
    case YAMD_HOTKEY_KEY_4: return CUI_KEY_4;
    case YAMD_HOTKEY_KEY_5: return CUI_KEY_5;
    case YAMD_HOTKEY_KEY_6: return CUI_KEY_6;
    case YAMD_HOTKEY_KEY_7: return CUI_KEY_7;
    case YAMD_HOTKEY_KEY_8: return CUI_KEY_8;
    case YAMD_HOTKEY_KEY_9: return CUI_KEY_9;
    case YAMD_HOTKEY_KEY_MINUS: return CUI_KEY_MINUS;
    case YAMD_HOTKEY_KEY_EQUAL: return CUI_KEY_EQUAL;
    case YAMD_HOTKEY_KEY_COMMA: return CUI_KEY_COMMA;
    case YAMD_HOTKEY_KEY_PERIOD: return CUI_KEY_PERIOD;
    case YAMD_HOTKEY_KEY_SLASH: return CUI_KEY_SLASH;
    case YAMD_HOTKEY_KEY_F1: return CUI_KEY_F1;
    case YAMD_HOTKEY_KEY_F2: return CUI_KEY_F2;
    case YAMD_HOTKEY_KEY_F3: return CUI_KEY_F3;
    case YAMD_HOTKEY_KEY_F4: return CUI_KEY_F4;
    case YAMD_HOTKEY_KEY_F5: return CUI_KEY_F5;
    case YAMD_HOTKEY_KEY_F6: return CUI_KEY_F6;
    case YAMD_HOTKEY_KEY_F7: return CUI_KEY_F7;
    case YAMD_HOTKEY_KEY_F8: return CUI_KEY_F8;
    case YAMD_HOTKEY_KEY_F9: return CUI_KEY_F9;
    case YAMD_HOTKEY_KEY_F10: return CUI_KEY_F10;
    case YAMD_HOTKEY_KEY_F11: return CUI_KEY_F11;
    case YAMD_HOTKEY_KEY_F12: return CUI_KEY_F12;
    case YAMD_HOTKEY_KEY_LEFT_BRACKET: return CUI_KEY_LEFT_BRACKET;
    case YAMD_HOTKEY_KEY_RIGHT_BRACKET: return CUI_KEY_RIGHT_BRACKET;
    case YAMD_HOTKEY_KEY_SEMICOLON: return CUI_KEY_SEMICOLON;
    case YAMD_HOTKEY_KEY_APOSTROPHE: return CUI_KEY_APOSTROPHE;
    case YAMD_HOTKEY_KEY_BACKSLASH: return CUI_KEY_BACKSLASH;
    case YAMD_HOTKEY_KEY_GRAVE: return CUI_KEY_GRAVE;
    default: return CUI_KEY_NONE;
    }
}

static int shell_hotkey_mods_from_cui(int mods) {
    int out = 0;
    if (mods & CUI_MOD_SHIFT) out |= YAMD_HOTKEY_MOD_SHIFT;
    if (mods & CUI_MOD_ALT) out |= YAMD_HOTKEY_MOD_ALT;
#if defined(__APPLE__)
    if (mods & CUI_MOD_PRIMARY) out |= YAMD_HOTKEY_MOD_PRIMARY;
    if (mods & CUI_MOD_CTRL) out |= YAMD_HOTKEY_MOD_CTRL;
#else
    if (mods & CUI_MOD_PRIMARY) out |= YAMD_HOTKEY_MOD_PRIMARY;
    if (mods & CUI_MOD_SUPER) out |= YAMD_HOTKEY_MOD_SUPER;
#endif
    return out;
}

static int shell_cui_mods_from_hotkey(int mods) {
    int out = 0;
    if (mods & YAMD_HOTKEY_MOD_SHIFT) out |= CUI_MOD_SHIFT;
    if (mods & YAMD_HOTKEY_MOD_ALT) out |= CUI_MOD_ALT;
#if defined(__APPLE__)
    if (mods & YAMD_HOTKEY_MOD_PRIMARY) out |= CUI_MOD_PRIMARY;
    if (mods & YAMD_HOTKEY_MOD_CTRL) out |= CUI_MOD_CTRL;
    if (mods & YAMD_HOTKEY_MOD_SUPER) out |= CUI_MOD_SUPER;
#else
    if (mods & (YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_CTRL)) out |= CUI_MOD_PRIMARY;
    if (mods & YAMD_HOTKEY_MOD_SUPER) out |= CUI_MOD_SUPER;
#endif
    return out;
}

static void shell_refresh_shortcut_labels(yamd_shell *shell) {
    int cmd;
    for (cmd = 0; cmd < (int)YAMD_CMD_COUNT; cmd++) {
        yamd_hotkey hk;
        shell->cmd_shortcut_show[cmd] = 0;
        shell->cmd_shortcut_label[cmd][0] = '\0';
        if (!yamd_keymap_is_known(&shell->keymap, (yamd_command)cmd)) continue;
        hk = yamd_keymap_binding(&shell->keymap, (yamd_command)cmd);
        if (hk.key == YAMD_HOTKEY_KEY_NONE) continue;
        if (yamd_keymap_format_combo(hk, shell->cmd_shortcut_label[cmd],
                                     sizeof shell->cmd_shortcut_label[cmd]))
            shell->cmd_shortcut_show[cmd] = 1;
    }
}

void yamd_shell_set_keymap(yamd_shell *shell, const yamd_keymap *keymap) {
    if (!shell || !keymap) return;
    shell->keymap = *keymap;
    shell_refresh_shortcut_labels(shell);
}

const yamd_keymap *yamd_shell_keymap(const yamd_shell *shell) {
    return shell ? &shell->keymap : NULL;
}

void yamd_shell_set_export_menu(yamd_shell *shell, const yamd_export_menu *menu) {
    if (!shell) return;
    if (menu) {
        shell->export_menu = *menu;
    } else {
        yamd_export_menu_init(&shell->export_menu);
    }
    yamd_export_menu_normalize(&shell->export_menu);
}

void yamd_shell_init(yamd_shell *shell) {
    memset(shell, 0, sizeof *shell);
    shell->tab_select_request = -1;
    shell->tab_close_request = -1;
    shell->tab_move_from = -1;
    shell->tab_move_to = -1;
    shell->sidebar_panel_request = -1;
    shell->slash_commit_index = -1;
    shell->sidebar_ratio_fallback = 0.25f;
    shell->outline_cache = NULL;
    shell->outline_drag_press = -1;
    shell->outline_drag_from = -1;
    shell->search_panel = NULL;
    shell->quick_index = NULL;
    shell->quick_open_selected = 0;
    shell->code_ui_block = -1;
    shell->code_ctrl_block = -1;
    shell->about_logo = YAMD_UI_IMAGE_NONE;
    shell->about_logo_dark = -1;
    yamd_keymap_init(&shell->keymap);
    shell->preferences_keymap = shell->keymap;
    snprintf(shell->preferences_language, sizeof shell->preferences_language, "%s", "en");
    yamd_export_menu_init(&shell->export_menu);
    yamd_export_menu_init(&shell->preferences_export_menu);
    shell_refresh_shortcut_labels(shell);
    yamd_editor_init(&shell->editor);
    yamd_doc_view_init(&shell->view);
    yamd_caret_set_init(&shell->alt_drag_preview);
    yamd_caret_set_init(&shell->pending_cursors);
    /* The rendered view is what the window opens on: a document, not its
     * source (docs/03 §3.1). Source mode is one command away. */
    shell->render = 1;
    shell->dark = 0;
    shell->show_status_bar = 1;
    shell->status_reading_wpm = 400;
    shell->view.overlay = paint_caret;
    shell->view.overlay_user = shell;
    shell->caret_blink_on = 1;
    shell->enlarge_width_idx = 1;
    shell->enlarge_color = yamd_an_palette_color(0);
    shell->enlarge_tool_key_pending = -1;
    yamd_an_cache_init(&shell->enlarge_an_cache);
    yamd_an_overlay_reset(&shell->enlarge_an_overlay);
}

void yamd_shell_free(yamd_shell *shell) {
    if (!shell) return;
    yamd_caret_set_free(&shell->alt_drag_preview);
    yamd_caret_set_free(&shell->pending_cursors);
    shell_tasks_shutdown(shell);
    free(shell->find_matches);
    shell->find_matches = NULL;
    shell->find_match_count = 0;
    shell_outline_free(shell);
    shell_search_panel_free(shell);
    shell_quick_index_free(shell);
    if (shell->about_logo != YAMD_UI_IMAGE_NONE && shell->about_logo_ui)
        yamd_ui_image_destroy(shell->about_logo_ui, shell->about_logo);
    shell->about_logo = YAMD_UI_IMAGE_NONE;
    shell->about_logo_ui = NULL;
    shell->about_logo_dark = -1;
    yamd_shell_enlarge_close(shell);
    if (shell->enlarge_hook_installed && yamd_ui_is_registered(shell->enlarge_ui_ptr))
        yamd_ui_set_modal_key_hook(shell->enlarge_ui_ptr, NULL, NULL);
    shell->enlarge_hook_installed = false;
    if (shell->enlarge_ui_ptr && yamd_ui_is_registered(shell->enlarge_ui_ptr))
        yamd_ui_set_ime_enabled((yamd_ui *)shell->enlarge_ui_ptr, 1);
    free(shell->enlarge_draft_pts);
    shell->enlarge_draft_pts = NULL;
    yamd_an_cache_free(&shell->enlarge_an_cache);
    yamd_diag_board_free(&shell->diagram_board);
    /* The view holds a picture in the context it last painted into, so it has
     * to go before the window's context does. */
    yamd_doc_view_free(&shell->view);
}

void yamd_shell_set_fonts(yamd_shell *shell, const struct yamd_font_chain *fonts) {
    if (!shell) return;
    yamd_doc_view_set_fonts(&shell->view, fonts);
}

/* Is this key an accelerator? Asked by the capture before it takes a key: an
 * accelerator left to CUI is one `cui_key_pressed` reports, which is the only
 * way the frame below can see it. The bindings come from the shell's keymap
 * (defaults in service/keymap.c, overrides from keybindings.jsonc). */
static int shell_wants_key(void *user, const yamd_ui_event *ev) {
    yamd_shell *shell = (yamd_shell *)user;
    int mods;
    if (!ev || ev->kind != YAMD_UI_EVENT_KEY) return 1;
    /* The menu bar's own keys are CUI's: F10 focuses it, and Alt is how a
     * mnemonic opens a menu. Leaving them with the canvas would put them in
     * the queue after the menu bar was already built for the frame, where
     * CUI's per-frame key state is cleared before the next build. */
    if (ev->raw == (int)CUI_KEY_F10) return 0;
    if (ev->alt) return 0;
    mods = (ev->ctrl ? CUI_MOD_CTRL : 0) | (ev->shift ? CUI_MOD_SHIFT : 0) |
           (ev->alt ? CUI_MOD_ALT : 0) | (ev->super ? CUI_MOD_SUPER : 0);
    /* The tab strip's own shortcuts (Ctrl+Tab, Ctrl+Shift+Tab, Ctrl+PageUp/Down
     * and Ctrl+W) are read by CUI's tab strip, which reports selection, close
     * and move results back to the app. Keeping them out of the canvas queue is
     * the same rule as the menu accelerators above. */
    if ((ev->raw == (int)CUI_KEY_W) && mods == CUI_MOD_PRIMARY) return 0;
    if ((ev->raw == (int)CUI_KEY_TAB) &&
        (mods == CUI_MOD_CTRL || mods == (CUI_MOD_CTRL | CUI_MOD_SHIFT)))
        return 0;
    if ((ev->raw == (int)CUI_KEY_PAGE_UP || ev->raw == (int)CUI_KEY_PAGE_DOWN) &&
        mods == CUI_MOD_CTRL)
        return 0;
    if (shell) {
        yamd_hotkey hk;
        hk.mods = shell_hotkey_mods_from_cui(mods);
        hk.key = shell_hotkey_key_from_cui((cui_key)ev->raw);
        if (yamd_keymap_has_hotkey(&shell->keymap, hk)) return 0;
    }
    return 1;
}

/* The accelerator this frame, if any. The key is read from CUI's own state (the
 * capture left it there), so this is the same `cui_shortcut` a popup uses. */
static yamd_shell_command take_shortcut(yamd_ui *ui, const yamd_shell *shell) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    int cmd;
    if (!shell) return YAMD_CMD_NONE;
    for (cmd = 1; cmd < (int)YAMD_CMD_COUNT; cmd++) {
        yamd_hotkey list[2];
        int n = yamd_keymap_command_hotkeys(&shell->keymap, (yamd_command)cmd, list), i;
        for (i = 0; i < n; i++) {
            cui_key key = shell_cui_key_from_hotkey(list[i].key);
            if (key == CUI_KEY_NONE) continue;
            if (cui_shortcut(ctx, shell_cui_mods_from_hotkey(list[i].mods), key))
                return (yamd_shell_command)cmd;
        }
    }
    return YAMD_CMD_NONE;
}

/* Paste is greyed when there is nothing to paste: asking the clipboard is a
 * platform call, cheap on the window's cache and free on a headless adapter. */
static int has_clipboard(const yamd_ui *ui) {
    const char *text = yamd_ui_clipboard(ui);
    return text && text[0] != '\0';
}

static int cmd_disabled(const yamd_shell *shell, const yamd_ui *ui, const yamd_doc *doc,
                        const yamd_cmd_entry *entry) {
    if (yamd_doc_readonly(doc) && yamd_cmd_modifies(entry->id)) return 1;
    switch (entry->avail) {
    case YAMD_CMD_AVAIL_EXPORT_ITEM: {
        int format = yamd_cmd_export_format(entry->id);
        return !shell || format < 0 || !yamd_export_menu_is_shown(&shell->export_menu, format);
    }
    case YAMD_CMD_AVAIL_ALWAYS: return 0;
    case YAMD_CMD_AVAIL_PATH: return doc->path == NULL;
    case YAMD_CMD_AVAIL_SELECTION: return !yamd_doc_has_selection(doc);
    case YAMD_CMD_AVAIL_CLIPBOARD: return !has_clipboard(ui);
    case YAMD_CMD_AVAIL_UNDO: return !yamd_doc_can_undo(doc);
    case YAMD_CMD_AVAIL_REDO: return !yamd_doc_can_redo(doc);
    case YAMD_CMD_AVAIL_LATER: return 1;
    default: return 1;
    }
}

/* FR-CMD-005: palette availability mirrors the menu rule, except that
 * AVAIL_EXPORT_ITEM only checks for a real export format here. The menu's
 * additional "checked into the custom export menu" test depends on a menu
 * visibility setting the palette is meant to bypass: every export format with
 * an implementation is executable from the palette. Read-only, path,
 * selection, clipboard, undo/redo and LATER stay identical to cmd_disabled. */
static int cmd_disabled_palette(const yamd_shell *shell, const yamd_ui *ui,
                                const yamd_doc *doc, const yamd_cmd_entry *entry) {
    (void)shell;
    if (!entry || !doc) return 1;
    if (yamd_doc_readonly(doc) && yamd_cmd_modifies(entry->id)) return 1;
    switch (entry->avail) {
    case YAMD_CMD_AVAIL_EXPORT_ITEM:
        return yamd_cmd_export_format(entry->id) < 0;
    case YAMD_CMD_AVAIL_ALWAYS: return 0;
    case YAMD_CMD_AVAIL_PATH: return doc->path == NULL;
    case YAMD_CMD_AVAIL_SELECTION: return !yamd_doc_has_selection(doc);
    case YAMD_CMD_AVAIL_CLIPBOARD: return !ui || !has_clipboard(ui);
    case YAMD_CMD_AVAIL_UNDO: return !yamd_doc_can_undo(doc);
    case YAMD_CMD_AVAIL_REDO: return !yamd_doc_can_redo(doc);
    case YAMD_CMD_AVAIL_LATER: return 1;
    default: return 1;
    }
}

static int cmd_checked(yamd_shell *shell, const yamd_doc *doc, const yamd_cmd_entry *entry) {
    switch (entry->checked) {
    case YAMD_CMD_CHECK_SOURCE_MODE: return shell->render == 0;
    case YAMD_CMD_CHECK_FOCUS_MODE: return shell->view.focus_mode != 0;
    case YAMD_CMD_CHECK_TYPEWRITER_MODE: return shell->view.typewriter != 0;
    case YAMD_CMD_CHECK_TYPEWRITER_STRICT: return shell->view.typewriter_strict != 0;
    case YAMD_CMD_CHECK_DARK_MODE: return shell->dark != 0;
    case YAMD_CMD_CHECK_REMOTE_IMAGES:
        return yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&shell->view));
    case YAMD_CMD_CHECK_SIDEBAR_VISIBLE: return shell->sidebar_visible != 0;
    case YAMD_CMD_CHECK_SIDEBAR_OUTLINE:
        return shell->sidebar_visible && shell->sidebar_panel == YAMD_SIDEBAR_OUTLINE;
    case YAMD_CMD_CHECK_SIDEBAR_FILES:
        return shell->sidebar_visible && shell->sidebar_panel == YAMD_SIDEBAR_FILES;
    case YAMD_CMD_CHECK_SIDEBAR_TREE:
        return shell->sidebar_visible && shell->sidebar_panel == YAMD_SIDEBAR_TREE;
    case YAMD_CMD_CHECK_SIDEBAR_BACKLINKS:
        return shell->sidebar_visible && shell->sidebar_panel == YAMD_SIDEBAR_BACKLINKS;
    case YAMD_CMD_CHECK_READ_ONLY:
        return yamd_doc_readonly(doc);
    case YAMD_CMD_CHECK_FULLSCREEN: return shell->fullscreen != 0;
    case YAMD_CMD_CHECK_ALWAYS_ON_TOP: return shell->always_on_top != 0;
    case YAMD_CMD_CHECK_DOC_REMOTE_IMAGES: return shell->doc_remote_images != 0;
    case YAMD_CMD_CHECK_NONE:
    default: return 0;
    }
}

/* One menu item from a command-table row. The item's label, shortcut text,
 * enabled state and check mark all come from the row; the caller chooses what
 * to do with the returned true. */
static const char *shell_cmd_shortcut_text(yamd_shell *shell, const yamd_cmd_entry *entry) {
    if (shell && yamd_keymap_is_known(&shell->keymap, entry->id)) {
        int cmd = (int)entry->id;
        return shell->cmd_shortcut_show[cmd] ? shell->cmd_shortcut_label[cmd] : NULL;
    }
    return entry->shortcut;
}

static const char *export_menu_display_label(yamd_shell *shell, int format) {
    const char *base = yamd_export_format_label(format);
    if (shell && format >= 0 && format < YAMD_EXPORT_FORMAT_COUNT &&
        shell->export_menu.label[format][0])
        return shell->export_menu.label[format];
    return base ? YAMD_T(base) : "";
}

/* The icon a command's menu item carries, from CUI's built-in set. The
 * command table stays free of UI headers; the switch has no default so the
 * compiler flags a new command that was not given an icon yet. */
static const char *cmd_icon(yamd_command id) {
    switch (id) {
    case YAMD_CMD_NONE:
    case YAMD_CMD_COUNT:
        return NULL;
    /* File */
    case YAMD_CMD_NEW: return CUI_ICON_FILE_TEXT;
    case YAMD_CMD_NEW_WINDOW: return CUI_ICON_MAXIMIZE_2;
    case YAMD_CMD_NEW_TAB: return CUI_ICON_PLUS;
    case YAMD_CMD_OPEN: return CUI_ICON_FOLDER_OPEN;
    case YAMD_CMD_QUICK_OPEN: return CUI_ICON_ZAP;
    case YAMD_CMD_SAVE: return CUI_ICON_SAVE;
    case YAMD_CMD_SAVE_AS: return CUI_ICON_SAVE;
    case YAMD_CMD_EXPORT: return CUI_ICON_SHARE_2;
    case YAMD_CMD_EXPORT_VISIBLE: return CUI_ICON_EYE;
    case YAMD_CMD_EXPORT_LAST: return CUI_ICON_REPEAT;
    case YAMD_CMD_EXPORT_HTML: return CUI_ICON_GLOBE;
    case YAMD_CMD_EXPORT_PDF: return CUI_ICON_FILE_TEXT;
    case YAMD_CMD_EXPORT_IMAGE: return CUI_ICON_IMAGE;
    case YAMD_CMD_EXPORT_DOCX: return CUI_ICON_FILE_TEXT;
    case YAMD_CMD_EXPORT_ODT: return CUI_ICON_FILE_TEXT;
    case YAMD_CMD_EXPORT_RTF: return CUI_ICON_FILE_TEXT;
    case YAMD_CMD_EXPORT_EPUB: return CUI_ICON_BOOKMARK;
    case YAMD_CMD_EXPORT_LATEX: return CUI_ICON_TYPE;
    case YAMD_CMD_EXPORT_MEDIAWIKI: return CUI_ICON_FILE_TEXT;
    case YAMD_CMD_REOPEN_CLOSED: return CUI_ICON_HISTORY;
    case YAMD_CMD_EXIT: return CUI_ICON_LOG_OUT;
    case YAMD_CMD_PREFERENCES: return CUI_ICON_SETTINGS;
    /* Edit */
    case YAMD_CMD_UNDO: return CUI_ICON_UNDO_2;
    case YAMD_CMD_REDO: return CUI_ICON_REDO_2;
    case YAMD_CMD_CUT: return CUI_ICON_SCISSORS;
    case YAMD_CMD_COPY: return CUI_ICON_COPY;
    case YAMD_CMD_PASTE: return CUI_ICON_CLIPBOARD;
    case YAMD_CMD_FIND: return CUI_ICON_SEARCH;
    case YAMD_CMD_REPLACE: return CUI_ICON_SEARCH;
    case YAMD_CMD_FIND_NEXT: return CUI_ICON_ARROW_DOWN;
    case YAMD_CMD_FIND_PREV: return CUI_ICON_ARROW_UP;
    case YAMD_CMD_FOCUS_MODE: return CUI_ICON_TARGET;
    case YAMD_CMD_TYPEWRITER_MODE: return CUI_ICON_ALIGN_LEFT;
    case YAMD_CMD_TYPEWRITER_STRICT: return CUI_ICON_BOOKMARK;
    /* View */
    case YAMD_CMD_COMMAND_PALETTE: return CUI_ICON_COMMAND;
    case YAMD_CMD_SOURCE_MODE: return CUI_ICON_TERMINAL;
    case YAMD_CMD_READ_ONLY: return CUI_ICON_LOCK;
    case YAMD_CMD_SIDEBAR_TOGGLE: return CUI_ICON_PANEL_LEFT;
    case YAMD_CMD_SIDEBAR_OUTLINE: return CUI_ICON_LIST;
    case YAMD_CMD_SIDEBAR_FILES: return CUI_ICON_FOLDER;
    case YAMD_CMD_SIDEBAR_TREE: return CUI_ICON_LAYERS;
    case YAMD_CMD_SIDEBAR_SEARCH: return CUI_ICON_SEARCH;
    case YAMD_CMD_SIDEBAR_BACKLINKS: return CUI_ICON_LINK;
    case YAMD_CMD_TOGGLE_DARK: return CUI_ICON_MOON;
    case YAMD_CMD_TOGGLE_REMOTE_IMAGES: return CUI_ICON_GLOBE;
    case YAMD_CMD_CHOOSE_CACHE_DIR: return CUI_ICON_FOLDER;
    case YAMD_CMD_SET_CACHE_DIR: return CUI_ICON_FOLDER;
    /* Format */
    case YAMD_CMD_BOLD: return CUI_ICON_BOLD;
    case YAMD_CMD_ITALIC: return CUI_ICON_ITALIC;
    case YAMD_CMD_STRIKE: return CUI_ICON_MINUS;
    case YAMD_CMD_CODE: return CUI_ICON_CODE;
    case YAMD_CMD_LINK: return CUI_ICON_LINK;
    case YAMD_CMD_IMAGE: return CUI_ICON_IMAGE;
    case YAMD_CMD_IMAGE_OPS: return CUI_ICON_SLIDERS_HORIZONTAL;
    case YAMD_CMD_UPLOAD_IMAGES: return CUI_ICON_UPLOAD;
    case YAMD_CMD_PARAGRAPH: return CUI_ICON_ALIGN_LEFT;
    case YAMD_CMD_HEADING_1:
    case YAMD_CMD_HEADING_2:
    case YAMD_CMD_HEADING_3:
    case YAMD_CMD_HEADING_4:
    case YAMD_CMD_HEADING_5:
    case YAMD_CMD_HEADING_6: return CUI_ICON_HASH;
    case YAMD_CMD_CODE_BLOCK: return CUI_ICON_SQUARE_TERMINAL;
    case YAMD_CMD_TABLE: return CUI_ICON_GRID_3X3;
    case YAMD_CMD_TABLE_INSERT_ROW: return CUI_ICON_PLUS;
    case YAMD_CMD_TABLE_DELETE_ROW: return CUI_ICON_MINUS;
    case YAMD_CMD_TABLE_INSERT_COL: return CUI_ICON_PLUS;
    case YAMD_CMD_TABLE_DELETE_COL: return CUI_ICON_MINUS;
    case YAMD_CMD_TABLE_MOVE_ROW_UP: return CUI_ICON_ARROW_UP;
    case YAMD_CMD_TABLE_MOVE_ROW_DOWN: return CUI_ICON_ARROW_DOWN;
    case YAMD_CMD_UNDERLINE: return CUI_ICON_TYPE;
    case YAMD_CMD_QUOTE: return CUI_ICON_ALIGN_LEFT;
    case YAMD_CMD_MATH_BLOCK: return CUI_ICON_CODE;
    case YAMD_CMD_ORDERED_LIST: return CUI_ICON_LIST;
    case YAMD_CMD_UNORDERED_LIST: return CUI_ICON_LIST;
    case YAMD_CMD_INDENT: return CUI_ICON_ARROW_DOWN;
    case YAMD_CMD_OUTDENT: return CUI_ICON_ARROW_UP;
    case YAMD_CMD_HEADING_PROMOTE: return CUI_ICON_HASH;
    case YAMD_CMD_HEADING_DEMOTE: return CUI_ICON_HASH;
    case YAMD_CMD_CLEAR_FORMAT: return CUI_ICON_TYPE;
    case YAMD_CMD_SELECT_LINE: return CUI_ICON_FILE_TEXT;
    case YAMD_CMD_SELECT_WORD: return CUI_ICON_TYPE;
    case YAMD_CMD_DELETE_WORD: return CUI_ICON_MINUS;
    case YAMD_CMD_SELECT_STYLE_RANGE: return CUI_ICON_TYPE;
    case YAMD_CMD_JUMP_TO_SELECTION: return CUI_ICON_TARGET;
    case YAMD_CMD_ZOOM_RESET: return CUI_ICON_SEARCH;
    case YAMD_CMD_ZOOM_IN: return CUI_ICON_PLUS;
    case YAMD_CMD_ZOOM_OUT: return CUI_ICON_MINUS;
    case YAMD_CMD_PASTE_PLAIN: return CUI_ICON_CLIPBOARD;
    case YAMD_CMD_COPY_MARKDOWN: return CUI_ICON_COPY;
    case YAMD_CMD_COPY_HTML: return CUI_ICON_CODE;
    case YAMD_CMD_COPY_UNSTYLED: return CUI_ICON_COPY;
    case YAMD_CMD_COPY_PLAIN: return CUI_ICON_COPY;
    case YAMD_CMD_REVERT: return CUI_ICON_HISTORY;
    case YAMD_CMD_FULLSCREEN: return CUI_ICON_MAXIMIZE_2;
    case YAMD_CMD_ALWAYS_ON_TOP: return CUI_ICON_LAYERS;
    case YAMD_CMD_CODE_INDENT: return CUI_ICON_CODE;
    case YAMD_CMD_DOC_REMOTE_IMAGES: return CUI_ICON_GLOBE;
    case YAMD_CMD_DIAGRAM_BOARD: return CUI_ICON_LAYERS;
    /* Help */
    case YAMD_CMD_ABOUT: return CUI_ICON_INFO;
    case YAMD_CMD_CHECK_UPDATE: return CUI_ICON_REFRESH_CW;
    }
    return NULL;
}

static int build_cmd_item(cui_ctx *ctx, yamd_shell *shell, const yamd_ui *ui,
                          const yamd_doc *doc, const yamd_cmd_entry *entry) {
    cui_menu_item_opts opts;
    const char *label = entry->label;
    int format = yamd_cmd_export_format(entry->id);
    if (format >= 0) label = export_menu_display_label(shell, format);
    else label = YAMD_T(entry->label);
    if (!label) label = entry->label;
    memset(&opts, 0, sizeof opts);
    opts.icon = cmd_icon(entry->id);
    opts.shortcut = shell_cmd_shortcut_text(shell, entry);
    opts.disabled = cmd_disabled(shell, ui, doc, entry) != 0;
    opts.checked = cmd_checked(shell, doc, entry) != 0;
    return cui_menu_item_ex(ctx, label, &opts) ? 1 : 0;
}

/* The menu bar from docs/03 §3.7, generated from the command table (docs/04
 * §4.6): adding a row to the table adds its item here and its context-menu
 * entry below without a second place to keep in step. */
static yamd_shell_command build_menu_bar(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc) {
    static const struct {
        yamd_cmd_menu menu;
        const char *label;
    } k_menus[] = {
        { YAMD_CMD_MENU_FILE, "File" },
        { YAMD_CMD_MENU_EDIT, "Edit" },
        { YAMD_CMD_MENU_VIEW, "View" },
        { YAMD_CMD_MENU_FORMAT, "Format" },
        { YAMD_CMD_MENU_EXPORT, "Export" },
        { YAMD_CMD_MENU_HELP, "Help" }
    };
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command chosen = YAMD_CMD_NONE;
    cui_menu_bar_opts mb;
    size_t m, i;

    /* The row is the window's own title bar (cui_app_desc.custom_title_bar),
     * which draws the hairline under it; a second one inside the row would
     * cut across the menus. */
    memset(&mb, 0, sizeof mb);
    mb.no_border = true;
    cui_menu_bar_begin(ctx, "menubar", &mb);
    for (m = 0; m < sizeof k_menus / sizeof k_menus[0]; m++) {
        int last_group = 0;
        if (!cui_menu_bar_menu_begin(ctx, YAMD_T(k_menus[m].label), NULL)) continue;
        if (k_menus[m].menu == YAMD_CMD_MENU_EXPORT) {
            /* Fixed rows first (Export with last settings), then the format
             * items in the custom export menu's order, skipping removed ones
             * (FR-IO-010). */
            int any = 0, k;
            for (i = 0; i < yamd_cmd_table_count; i++) {
                const yamd_cmd_entry *entry = &yamd_cmd_table[i];
                if (!(entry->place & YAMD_CMD_IN_MENU) || entry->menu != YAMD_CMD_MENU_EXPORT ||
                    yamd_cmd_export_format(entry->id) >= 0)
                    continue;
                if (any && entry->group != last_group) cui_menu_separator(ctx);
                any = 1;
                last_group = entry->group;
                if (build_cmd_item(ctx, shell, ui, doc, entry)) chosen = entry->id;
            }
            for (k = 0; k < YAMD_EXPORT_FORMAT_COUNT; k++) {
                int ef = shell->export_menu.order[k];
                const yamd_cmd_entry *entry;
                if (ef < 0 || ef >= YAMD_EXPORT_FORMAT_COUNT ||
                    !yamd_export_menu_is_shown(&shell->export_menu, ef))
                    continue;
                entry = yamd_cmd_find(yamd_cmd_for_export_format(ef));
                if (!entry) continue;
                if (any && entry->group != last_group) cui_menu_separator(ctx);
                any = 1;
                last_group = entry->group;
                if (build_cmd_item(ctx, shell, ui, doc, entry)) chosen = entry->id;
            }
        } else {
            for (i = 0; i < yamd_cmd_table_count; i++) {
                const yamd_cmd_entry *entry = &yamd_cmd_table[i];
                if (!(entry->place & YAMD_CMD_IN_MENU) || entry->menu != k_menus[m].menu)
                    continue;
                if (last_group != 0 && entry->group != last_group) cui_menu_separator(ctx);
                last_group = entry->group;
                if (build_cmd_item(ctx, shell, ui, doc, entry)) chosen = entry->id;
            }
        }
        cui_menu_bar_menu_end(ctx);
    }
    cui_menu_bar_end(ctx);
    return chosen;
}

/* The right-click menu for the block kind remembered at the last right click:
 * the same command rows, filtered to the ones that can act on that block. */
static yamd_shell_command build_context_menu(yamd_shell *shell, yamd_ui *ui,
                                             const yamd_doc *doc) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command chosen = YAMD_CMD_NONE;
    int any = 0, last_group = 0;
    size_t i;
    static char spell_learn_label[192];
    if (!cui_context_menu_begin(ctx, "editor-context")) return YAMD_CMD_NONE;
    /* Spelling suggestions come first, then Learn word, then the regular
     * block commands. Suggestions are recomputed each frame from the word
     * remembered at the right click. */
    if (shell->spell_menu_hit && shell->spell_menu_word[0] && shell->view.spell) {
        yamd_spell_suggestions sug;
        int clicked_sug = -1, clicked_learn = 0, k;
        yamd_spell_suggest(shell->view.spell, shell->spell_menu_word,
                           strlen(shell->spell_menu_word), &sug);
        for (k = 0; k < sug.count; k++) {
            cui_menu_item_opts opts;
            memset(&opts, 0, sizeof opts);
            if (cui_menu_item_ex(ctx, sug.words[k], &opts)) clicked_sug = k;
        }
        if (sug.count > 0) cui_menu_separator(ctx);
        snprintf(spell_learn_label, sizeof spell_learn_label, "%s \"%s\"",
                 YAMD_T("Learn word"), shell->spell_menu_word);
        {
            cui_menu_item_opts opts;
            memset(&opts, 0, sizeof opts);
            if (cui_menu_item_ex(ctx, spell_learn_label, &opts)) clicked_learn = 1;
        }
        cui_menu_separator(ctx);
        any = 0;
        if (clicked_sug >= 0) {
            shell->spell_replace_start = shell->spell_menu_start;
            shell->spell_replace_end = shell->spell_menu_end;
            snprintf(shell->spell_replace_word, sizeof shell->spell_replace_word, "%s",
                     shell->spell_menu_word);
            snprintf(shell->spell_replace_with, sizeof shell->spell_replace_with, "%s",
                     sug.words[clicked_sug]);
            shell->spell_replace_pending = 1;
            shell->spell_menu_hit = 0;
        } else if (clicked_learn) {
            snprintf(shell->spell_learn_word, sizeof shell->spell_learn_word, "%s",
                     shell->spell_menu_word);
            shell->spell_learn_pending = 1;
            shell->spell_menu_hit = 0;
        }
    }
    for (i = 0; i < yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *entry = &yamd_cmd_table[i];
        if (!yamd_cmd_in_context(entry, shell->context_kind)) continue;
        if (any && entry->group != last_group) cui_menu_separator(ctx);
        any = 1;
        last_group = entry->group;
        if (build_cmd_item(ctx, shell, ui, doc, entry)) chosen = entry->id;
    }
    cui_context_menu_end(ctx);
    return chosen;
}

/* Which context-menu capabilities the block holding `offset` offers. The
 * parse is one-off on a right click, not a per-frame cost. */
static yamd_cmd_context shell_context_kind(const yamd_doc *doc, size_t offset) {
    yamd_md_options options;
    yamd_md_document *md;
    yamd_cmd_context kind = YAMD_CMD_CTX_TEXT;
    int lo = 0, hi, count;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    md = yamd_md_parse(yamd_doc_text(doc), doc->len, &options);
    if (!md) return kind;
    count = yamd_md_block_count(md);
    hi = count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        size_t s = 0, e = 0;
        const yamd_md_node *node = yamd_md_block_at(md, mid, &s, &e);
        if (!node) break;
        if (offset < s) {
            hi = mid;
        } else if (offset >= e && mid + 1 < count) {
            lo = mid + 1;
        } else {
            switch (node->type) {
            case YAMD_MD_PARAGRAPH:
            case YAMD_MD_HEADING: kind = YAMD_CMD_CTX_TEXT; break;
            case YAMD_MD_LIST:
            case YAMD_MD_BLOCK_QUOTE: kind = YAMD_CMD_CTX_INLINE; break;
            case YAMD_MD_TABLE: kind = YAMD_CMD_CTX_TABLE; break;
            case YAMD_MD_DIAGRAM_BLOCK:
            case YAMD_MD_CODE_BLOCK: kind = YAMD_CMD_CTX_CLIP; break;
            default: kind = YAMD_CMD_CTX_CLIP; break;
            }
            break;
        }
    }
    yamd_md_free(md);
    return kind;
}

/* One tab per open document (docs/03 §3.2). CUI owns the strip's geometry,
 * clicks, drag reordering and the Ctrl+W / Ctrl+Tab shortcuts; it only reports
 * what changed. Selection, move and close requests are stored here for the app
 * to carry out after the frame, because changing the active document or the
 * tab order is the app's to do. On a move the final `active` index is the
 * selection in the new order (a press on a tab selects it before the drag, and
 * CUI folds that into the returned index), so it is passed on even when the
 * numeric index happens to match last frame's. */
static void build_tabs(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_doc_tab tabs[YAMD_SHELL_MAX_TABS];
    cui_doc_tabs_opts opts;
    cui_doc_tabs_result res;
    int count = frame->tab_count, i, active;

    if (!frame->tabs || count <= 0) return;
    if (count > YAMD_SHELL_MAX_TABS) count = YAMD_SHELL_MAX_TABS;
    for (i = 0; i < count; i++) {
        tabs[i].title = frame->tabs[i].title ? frame->tabs[i].title : YAMD_T("Untitled");
        tabs[i].icon = NULL;
        tabs[i].tooltip = NULL;
        tabs[i].dirty = frame->tabs[i].dirty != 0;
    }
    memset(&opts, 0, sizeof opts);
    opts.shortcuts = true;
    active = frame->active_tab;
    if (active < 0 || active >= count) active = 0;
    shell->tab_move_from = -1;
    shell->tab_move_to = -1;
    shell->tab_select_request = -1;
    res = cui_doc_tabs_ex(ctx, "tabs", tabs, count, &active, &opts);
    if (res.close >= 0) shell->tab_close_request = res.close;
    if (res.move_from >= 0 && res.move_to >= 0) {
        shell->tab_move_from = res.move_from;
        shell->tab_move_to = res.move_to;
    }
    if (res.changed || res.move_from >= 0 || active != frame->active_tab)
        shell->tab_select_request = active;
}

/* The conflict dialog from docs/03 §3.9.10: the file changed on disk while the
 * document has unsaved edits. Three choices in the order the spec lists them;
 * nothing on disk is written until the app handles the choice next frame. */
static void build_conflict_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts button;

    if (!shell->conflict_open) return;
    memset(&opts, 0, sizeof opts);
    opts.width = 560;
    opts.no_close_button = true;
    opts.description =
        YAMD_T("The file changed on disk while you have unsaved edits. Keep your edits and "
        "overwrite the file, discard them and reload the version on disk, or save your "
        "edits as a copy.");
    if (!cui_dialog_begin(ctx, YAMD_T("File Changed on Disk"), &shell->conflict_open, &opts)) return;
    cui_dialog_footer_begin(ctx);
    memset(&button, 0, sizeof button);
    button.variant = CUI_BUTTON_PRIMARY;
    if (cui_button_ex(ctx, YAMD_T("Keep My Edits"), &button)) {
        shell->conflict_choice = YAMD_CONFLICT_KEEP_MINE;
        shell->conflict_open = false;
    }
    memset(&button, 0, sizeof button);
    if (cui_button_ex(ctx, YAMD_T("Reload from Disk"), &button)) {
        shell->conflict_choice = YAMD_CONFLICT_RELOAD_DISK;
        shell->conflict_open = false;
    }
    memset(&button, 0, sizeof button);
    if (cui_button_ex(ctx, YAMD_T("Save a Copy"), &button)) {
        shell->conflict_choice = YAMD_CONFLICT_SAVE_COPY;
        shell->conflict_open = false;
    }
    cui_dialog_footer_end(ctx);
    cui_dialog_end(ctx);
}

/* The sidebar's four panels, in the order the nav strip shows them. */
static const char *const k_sidebar_titles[5] = {
    "Outline", "File list", "File tree", "Search", "Backlinks"
};

/* ---- outline cache ------------------------------------------------------- */

typedef struct yamd_outline_item {
    int level;          /* 1..6 */
    size_t offset;      /* source offset to put the caret on and scroll to */
    size_t start;       /* line start of the heading (container marker included) */
    int top_level;      /* 1: a top-level heading, 0: inside a quote/list/... */
    uint64_t key;       /* identity of the heading for collapse state */
    char *title;        /* malloc'd visible heading text */
} yamd_outline_item;

typedef struct yamd_outline_cache {
    int valid;
    unsigned tab_id;
    unsigned revision;
    const void *md;
    yamd_outline_item *items;
    int count;
    int cap;
} yamd_outline_cache;

static void outline_cache_clear(yamd_outline_cache *c) {
    int i;
    if (!c) return;
    for (i = 0; i < c->count; i++) free(c->items[i].title);
    free(c->items);
    memset(c, 0, sizeof *c);
}

static void outline_collapse_clear(yamd_shell *shell) {
    if (!shell) return;
    free(shell->outline_collapsed);
    shell->outline_collapsed = NULL;
    shell->outline_collapsed_count = 0;
    shell->outline_collapsed_cap = 0;
}

static void shell_outline_free(yamd_shell *shell) {
    if (!shell) return;
    outline_collapse_clear(shell);
    if (!shell->outline_cache) return;
    outline_cache_clear(shell->outline_cache);
    free(shell->outline_cache);
    shell->outline_cache = NULL;
}

static void outline_cache_add(yamd_outline_cache *c, int level, size_t offset, size_t start,
                              int top_level, char *title) {
    if (!title) return;
    if (c->count >= c->cap) {
        int nc = c->cap ? c->cap * 2 : 16;
        yamd_outline_item *ni = (yamd_outline_item *)realloc(c->items, sizeof *ni * (size_t)nc);
        if (!ni) {
            free(title);
            return;
        }
        c->items = ni;
        c->cap = nc;
    }
    c->items[c->count].level = level;
    c->items[c->count].offset = offset;
    c->items[c->count].start = start;
    c->items[c->count].top_level = top_level;
    c->items[c->count].key = 0;
    c->items[c->count].title = title;
    c->count++;
}

/* The visible text of a heading: the decoded TEXT atoms of its block (marks
 * like the leading hashes and emphasis delimiters are left out). */
static char *outline_heading_title(yamd_md_document *md, yamd_md_node *node) {
    yamd_atoms atoms;
    char *buf = NULL;
    size_t len = 0, cap = 0;
    int i;

    yamd_md_ensure_inlines(md, node);
    yamd_atoms_init(&atoms);
    if (yamd_model_block(md, node, &atoms) == 0) {
        for (i = 0; i < atoms.count; i++) {
            const yamd_atom *a = &atoms.items[i];
            size_t need;
            if (a->kind != YAMD_ATOM_TEXT || !a->text || a->text_len == 0) continue;
            if (len >= (size_t)-1 || a->text_len > (size_t)-1 - len - 1) break;
            need = len + a->text_len + 1;
            if (need > cap) {
                size_t nc = cap ? (cap > (size_t)-1 / 2 ? need : cap * 2) : 32;
                char *nb;
                while (nc < need) {
                    if (nc > (size_t)-1 / 2) {
                        nc = need;
                        break;
                    }
                    nc *= 2;
                }
                nb = (char *)realloc(buf, nc);
                if (!nb) break;
                buf = nb;
                cap = nc;
            }
            if (!buf) break;
            memcpy(buf + len, a->text, a->text_len);
            len += a->text_len;
        }
    }
    yamd_atoms_free(&atoms);
    if (!buf) {
        buf = (char *)malloc(1);
        if (!buf) return NULL;
        len = 0;
    }
    buf[len] = '\0';
    while (len > 0 && (buf[len - 1] == ' ' || buf[len - 1] == '\t' || buf[len - 1] == '\r'))
        buf[--len] = '\0';
    if (len == 0) {
        const char *fallback = YAMD_T("(heading)");
        char *fb = (char *)malloc(strlen(fallback) + 1);
        free(buf);
        if (!fb) return NULL;
        memcpy(fb, fallback, strlen(fallback) + 1);
        return fb;
    }
    return buf;
}

static void outline_collect(yamd_outline_cache *c, yamd_md_document *md, yamd_md_node *node,
                            int nested) {
    if (!node) return;
    if (node->type == YAMD_MD_HEADING) {
        size_t off = node->start;
        char *title;
        if (node->content_start > node->start && node->content_start <= node->end)
            off = node->content_start;
        title = outline_heading_title(md, node);
        outline_cache_add(c, node->level, off, node->start, nested ? 0 : 1, title);
        return;
    }
    if (node->type == YAMD_MD_BLOCK_QUOTE || node->type == YAMD_MD_LIST ||
        node->type == YAMD_MD_ITEM || node->type == YAMD_MD_FOOTNOTE_DEF) {
        yamd_md_node *ch;
        for (ch = node->first_child; ch; ch = ch->next) outline_collect(c, md, ch, 1);
    }
}

static uint64_t outline_heading_key(int level, const char *title) {
    uint64_t h = 1469598103934665603ull;
    const char *p;
    h ^= (uint64_t)(unsigned char)level;
    h *= 1099511628211ull;
    for (p = title ? title : ""; *p; p++) {
        h ^= (uint64_t)(unsigned char)*p;
        h *= 1099511628211ull;
    }
    return h ? h : 1;
}

/* Gives every heading a key of level, text and occurrence (same level and text
 * headings get successive occurrence numbers), so folding follows a heading
 * across edits that insert or delete other headings before it. Also moves each
 * heading's start to its line start so nested headings carry their container
 * markers (`> `, list markers) when their section source is moved. */
static void outline_prepare_items(yamd_outline_cache *c, const char *text, size_t len) {
    struct key_slot {
        uint64_t base;
        int count;
    } *tab = NULL;
    size_t cap = 1, i;
    int k;

    for (k = 0; k < c->count; k++) {
        size_t ls = c->items[k].start;
        while (ls > 0 && ls <= len && text[ls - 1] != '\n') ls--;
        c->items[k].start = ls;
    }
    while (cap < (size_t)c->count * 2 + 1) cap <<= 1;
    tab = (struct key_slot *)calloc(cap, sizeof *tab);
    for (k = 0; k < c->count; k++) {
        uint64_t base = outline_heading_key(c->items[k].level, c->items[k].title);
        int occ = 0;
        if (tab) {
            size_t idx = (size_t)base & (cap - 1);
            while (tab[idx].base && tab[idx].base != base) idx = (idx + 1) & (cap - 1);
            if (!tab[idx].base) {
                tab[idx].base = base;
                tab[idx].count = 1;
            } else {
                occ = tab[idx].count++;
            }
        }
        c->items[k].key = base + (uint64_t)occ * 0x9E3779B97F4A7C15ull;
        if (!c->items[k].key) c->items[k].key = 1;
    }
    free(tab);
    (void)i;
}

/* Builds the heading list of one snapshot: `c` is emptied first and the items
 * come out with offsets into `text`. Parses its own tree (blocks now, inlines
 * only for headings), so it can run on a worker thread. */
static void outline_build(yamd_outline_cache *c, const char *text, size_t len) {
    yamd_md_options md_options;
    yamd_md_document *md;
    int blocks, i;

    if (!c) return;
    outline_cache_clear(c);
    md = NULL;
    if (text || len == 0) {
        yamd_md_options_typora(&md_options);
        md_options.defer_inlines = 1;
        md = yamd_md_parse(text ? text : "", len, &md_options);
    }
    if (!md) return;
    blocks = yamd_md_block_count(md);
    for (i = 0; i < blocks; i++) {
        size_t s = 0, e = 0;
        yamd_md_node *node = yamd_md_block_at(md, i, &s, &e);
        if (node) outline_collect(c, md, node, 0);
    }
    outline_prepare_items(c, text ? text : "", len);
    yamd_md_free(md);
}

/* A snapshot of the document text for a background outline rebuild. */
static char *outline_snapshot(const yamd_doc *doc, size_t len) {
    const char *text;
    char *copy;
    if (len == 0) return NULL;
    text = yamd_doc_text(doc);
    if (!text) return NULL;
    copy = (char *)malloc(len);
    if (copy) memcpy(copy, text, len);
    return copy;
}

static void outline_cache_move(yamd_outline_cache *dst, yamd_outline_cache *src) {
    if (!dst || !src) return;
    outline_cache_clear(dst);
    *dst = *src;
    memset(src, 0, sizeof *src);
}

static void shell_outline_work(void *user) {
    struct yamd_shell_job *job = (struct yamd_shell_job *)user;
    yamd_outline_cache *c;
    if (job->cancelled) return;
    c = (yamd_outline_cache *)calloc(1, sizeof *c);
    if (!c) return;
    outline_build(c, job->text ? job->text : "", job->text_len);
    free(job->text);
    job->text = NULL;
    c->valid = 1;
    c->tab_id = job->tab_id;
    c->revision = job->revision;
    job->outline = c;
}

/* Rebuilds the cached outline when the document or tab changed. The parse
 * runs on the outline worker: the frame only snapshots the text and submits,
 * keeps showing the previous heading list until the result for this revision
 * arrives, and adopts it in shell_tasks_poll. While a job for the same tab is
 * still running new revisions wait for it instead of queueing another parse;
 * a tab switch cancels the old job. Without a worker the rebuild is done in
 * place. */
static void ensure_outline(yamd_shell *shell, const yamd_shell_frame *frame) {
    yamd_outline_cache *c = shell->outline_cache;
    struct yamd_shell_job *job;
    size_t len;
    if (!c) {
        c = (yamd_outline_cache *)calloc(1, sizeof *c);
        if (!c) {
            shell->outline_count = 0;
            return;
        }
        shell->outline_cache = c;
    }
    if (shell->outline_tab_id != frame->active_tab_id) {
        shell->outline_tab_id = frame->active_tab_id;
        outline_collapse_clear(shell);
        shell->outline_drag_press = -1;
        shell->outline_drag_from = -1;
        shell->outline_drag_active = 0;
    }
    if (c->valid && c->tab_id == frame->active_tab_id && c->revision == frame->doc->revision) {
        shell->outline_count = c->count;
        return;
    }
    if (shell->outline_job) {
        /* One job at a time: a newer revision of the same document is picked
         * up after this one lands (the next frame sees the revision mismatch
         * and submits a snapshot of the latest text). */
        if (shell->outline_job->tab_id == frame->active_tab_id) return;
        shell->outline_job->cancelled = 1;
        shell->outline_job = NULL;
    }
    if (!shell->outline_tasks) shell->outline_tasks = yamd_task_queue_new();
    job = shell_job_new(3);
    if (job) {
        len = frame->doc->len;
        job->text = len ? outline_snapshot(frame->doc, len) : NULL;
        if (len == 0 || job->text) {
            job->text_len = len;
            job->tab_id = frame->active_tab_id;
            job->revision = frame->doc->revision;
            if (shell->outline_tasks &&
                yamd_task_queue_submit(shell->outline_tasks, shell_outline_work, job)) {
                shell->outline_job = job;
                return;
            }
        }
        shell_job_free(job);
    }
    /* Fallback: build it here so the panel still updates. */
    c->valid = 1;
    c->tab_id = frame->active_tab_id;
    c->revision = frame->doc->revision;
    len = frame->doc->len;
    outline_build(c, len ? yamd_doc_text(frame->doc) : "", len);
    shell->outline_count = c->count;
}

/* ---- search panel state -------------------------------------------------- */

typedef struct yamd_search_panel {
    char query[256];
    int case_sensitive;
    int whole_word;
    char root[1024];
    yamd_search_results results;
    int have_root;
    /* The parameters of the latest submitted search (or the last applied one)
     * and whether a background job for them is still running. */
    char req_query[256];
    char req_root[1024];
    int req_case;
    int req_whole;
    int req_valid;
    int searching;
} yamd_search_panel;

static void shell_search_panel_free(yamd_shell *shell) {
    if (!shell || !shell->search_panel) return;
    yamd_search_results_free(&shell->search_panel->results);
    free(shell->search_panel);
    shell->search_panel = NULL;
}

static yamd_search_panel *shell_search_panel_get(yamd_shell *shell) {
    if (!shell->search_panel) {
        yamd_search_panel *sp = (yamd_search_panel *)calloc(1, sizeof *sp);
        if (!sp) return NULL;
        yamd_search_results_init(&sp->results);
        shell->search_panel = sp;
    }
    return shell->search_panel;
}

/* The search panel keeps its last query and submits a background search when
 * the query, options or folder changed; a superseded job is cancelled and its
 * result discarded when it arrives. */
static void search_panel_run(yamd_shell *shell, yamd_search_panel *sp, const char *root) {
    struct yamd_shell_job *job;
    if (!shell || !sp) return;
    if (shell->search_job) {
        shell->search_job->cancelled = 1;
        shell->search_job = NULL;
    }
    shell->search_pending = 0;
    sp->searching = 0;
    snprintf(sp->root, sizeof sp->root, "%s", root ? root : "");
    sp->have_root = 1;
    snprintf(sp->req_root, sizeof sp->req_root, "%s", sp->root);
    snprintf(sp->req_query, sizeof sp->req_query, "%s", sp->query);
    sp->req_case = sp->case_sensitive ? 1 : 0;
    sp->req_whole = sp->whole_word ? 1 : 0;
    sp->req_valid = 1;
    yamd_search_results_free(&sp->results);
    shell->search_files = 0;
    shell->search_matches = 0;
    if (!sp->root[0] || !sp->query[0]) return;
    if (!shell->tasks) shell->tasks = yamd_task_queue_new();
    job = shell_job_new(1);
    if (!job) {
        (void)yamd_search_run(sp->root, sp->query, sp->case_sensitive, sp->whole_word,
                              &sp->results);
        shell->search_files = sp->results.file_count;
        shell->search_matches = sp->results.total;
        return;
    }
    snprintf(job->root, sizeof job->root, "%s", sp->root);
    snprintf(job->query, sizeof job->query, "%s", sp->query);
    job->case_sensitive = sp->case_sensitive ? 1 : 0;
    job->whole_word = sp->whole_word ? 1 : 0;
    if (!shell->tasks || !yamd_task_queue_submit(shell->tasks, shell_search_work, job)) {
        job->cancelled = 1;
        shell_job_free(job);
        (void)yamd_search_run(sp->root, sp->query, sp->case_sensitive, sp->whole_word,
                              &sp->results);
        shell->search_files = sp->results.file_count;
        shell->search_matches = sp->results.total;
        return;
    }
    shell->search_job = job;
    shell->search_pending = 1;
    sp->searching = 1;
}

/* ---- sidebar panel rendering --------------------------------------------- */

/* CUI text/label controls stop showing a string at "##" (the hidden key marker
 * used by tabs and ids); user content such as Markdown line snippets can
 * contain it, so display copies collapse "##" to "#". */
static void display_sanitize(const char *src, char *out, size_t cap) {
    size_t i = 0, o = 0;
    if (!out || cap == 0) return;
    if (!src) src = "";
    while (src[i] && o + 1 < cap) {
        if (src[i] == '#' && src[i + 1] == '#') {
            i++;
            continue;
        }
        out[o++] = src[i++];
        if (o + 4 >= cap) break;
    }
    out[o] = '\0';
}

/* Collapsed headings of the active tab: a list of heading keys (level, text
 * and occurrence), so a fold stays on its heading when headings are inserted or
 * deleted before it. */
static int outline_is_collapsed(yamd_shell *shell, const yamd_outline_cache *c, int index) {
    uint64_t key;
    int k;
    if (!shell || !c || index < 0 || index >= c->count) return 0;
    key = c->items[index].key;
    for (k = 0; k < shell->outline_collapsed_count; k++)
        if (shell->outline_collapsed[k] == key) return 1;
    return 0;
}

static void outline_set_collapsed(yamd_shell *shell, const yamd_outline_cache *c, int index,
                                  int on) {
    uint64_t key;
    int k;
    if (!shell || !c || index < 0 || index >= c->count) return;
    key = c->items[index].key;
    for (k = 0; k < shell->outline_collapsed_count; k++)
        if (shell->outline_collapsed[k] == key) break;
    if (on) {
        if (k < shell->outline_collapsed_count) return;
        if (shell->outline_collapsed_count >= shell->outline_collapsed_cap) {
            int nc = shell->outline_collapsed_cap ? shell->outline_collapsed_cap * 2 : 16;
            unsigned long long *na = (unsigned long long *)realloc(
                shell->outline_collapsed, sizeof *na * (size_t)nc);
            if (!na) return;
            shell->outline_collapsed = na;
            shell->outline_collapsed_cap = nc;
        }
        shell->outline_collapsed[shell->outline_collapsed_count++] = key;
    } else if (k < shell->outline_collapsed_count) {
        shell->outline_collapsed[k] =
            shell->outline_collapsed[--shell->outline_collapsed_count];
    }
}

/* Drops folded keys whose heading disappeared (deleted or edited text), so the
 * list does not grow without bound. */
static void outline_collapse_prune(yamd_shell *shell, const yamd_outline_cache *c) {
    int w = 0, k, i;
    if (!shell || !c) return;
    for (k = 0; k < shell->outline_collapsed_count; k++) {
        uint64_t key = shell->outline_collapsed[k];
        int found = 0;
        for (i = 0; i < c->count; i++) {
            if (c->items[i].key == key) {
                found = 1;
                break;
            }
        }
        if (found) shell->outline_collapsed[w++] = key;
    }
    shell->outline_collapsed_count = w;
}

/* Source end of a heading's section: the start of the next heading at the same
 * or a shallower level, or the end of the document. */
static size_t outline_section_end(const yamd_outline_cache *c, int index, size_t doc_len) {
    int k;
    for (k = index + 1; k < c->count; k++)
        if (c->items[k].level <= c->items[index].level) return c->items[k].start;
    return doc_len;
}

/* Outline drag-reorder (docs/03 §3.4.1): pressing a heading row and dragging
 * past a small threshold picks it up; releasing over another visible row drops
 * its section before the target (upper half) or after its section (lower
 * half). The result is a source splice handed to the app through
 * outline_move_*. Clicking without dragging is left to the row's own jump. */
static void outline_handle_drag(yamd_shell *shell, cui_ctx *ctx,
                                const yamd_outline_cache *c, const yamd_shell_frame *frame,
                                int hover_item, int hover_after) {
    cui_vec2 mp = cui_mouse_pos(ctx);
    int down = cui_mouse_down(ctx, CUI_MOUSE_LEFT) ? 1 : 0;
    int pressed = cui_mouse_clicked(ctx, CUI_MOUSE_LEFT) ? 1 : 0;
    int readonly = yamd_doc_readonly(frame->doc) ? 1 : 0;

    if (pressed) {
        if (!readonly && hover_item >= 0) {
            shell->outline_drag_press = hover_item;
            shell->outline_drag_press_x = mp.x;
            shell->outline_drag_press_y = mp.y;
            shell->outline_drag_from = -1;
            shell->outline_drag_active = 0;
        } else {
            shell->outline_drag_press = -1;
            shell->outline_drag_from = -1;
            shell->outline_drag_active = 0;
        }
    }
    if (down && shell->outline_drag_press >= 0 && shell->outline_drag_from < 0) {
        float dx = mp.x - shell->outline_drag_press_x;
        float dy = mp.y - shell->outline_drag_press_y;
        if (dx * dx + dy * dy > 16.0f && !readonly) {
            shell->outline_drag_from = shell->outline_drag_press;
            shell->outline_drag_active = 1;
        }
    }
    if (!down && shell->outline_drag_press >= 0) {
        if (shell->outline_drag_active && shell->outline_drag_from >= 0 && hover_item >= 0 &&
            hover_item != shell->outline_drag_from && c && c->valid &&
            c->tab_id == frame->active_tab_id && c->revision == frame->doc->revision &&
            c->items[shell->outline_drag_from].top_level == c->items[hover_item].top_level) {
            int from = shell->outline_drag_from;
            size_t len = frame->doc->len;
            size_t a = c->items[from].start;
            size_t b = outline_section_end(c, from, len);
            size_t p = hover_after ? outline_section_end(c, hover_item, len)
                                   : c->items[hover_item].start;
            if (a < b && b <= len && p <= len && !(p > a && p < b) && p != a && p != b) {
                shell->outline_move_pending = 1;
                shell->outline_move_start = a;
                shell->outline_move_end = b;
                shell->outline_move_at = p;
                shell->outline_move_top_level = c->items[from].top_level;
            }
        }
        shell->outline_drag_press = -1;
        shell->outline_drag_from = -1;
        shell->outline_drag_active = 0;
    }
    if (!down && shell->outline_drag_press < 0) {
        shell->outline_drag_from = -1;
        shell->outline_drag_active = 0;
    }
}

/* Each outline tree depth owns one 22pt column: ancestor columns draw a 1pt
 * vertical guide line down the centre (aligned with the parent chevron above),
 * and the row's own last column holds its disclosure chevron or a same-width
 * spacer so sibling labels line up. */
#define OUTLINE_INDENT_STEP 22.0f
#define OUTLINE_ROW_HEIGHT 32.0f

static void outline_add_guide_line(cui_ctx *ctx, int item_index, int slot_index) {
    char slot_id[64], line_id[64];
    cui_box slot, line;
    snprintf(slot_id, sizeof slot_id, "outline-guide-slot-%d-%d", item_index, slot_index);
    snprintf(line_id, sizeof line_id, "outline-guide-%d-%d", item_index, slot_index);
    memset(&slot, 0, sizeof slot);
    slot.id = slot_id;
    slot.width = CUI_PX(OUTLINE_INDENT_STEP);
    slot.height = CUI_PX(OUTLINE_ROW_HEIGHT);
    slot.dir = CUI_COLUMN;
    slot.align = CUI_ALIGN_CENTER;
    cui_box_begin(ctx, &slot);
    memset(&line, 0, sizeof line);
    line.id = line_id;
    line.width = CUI_PX(1.0f);
    line.height = CUI_PX(OUTLINE_ROW_HEIGHT);
    line.bg = cui_mix(cui_color_of(ctx, CUI_COLOR_BORDER),
                      cui_color_of(ctx, CUI_COLOR_BORDER_STRONG), 0.25f);
    cui_box_begin(ctx, &line);
    cui_box_end(ctx);
    cui_box_end(ctx);
}

static void build_outline_panel(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_outline_cache *c;
    cui_box body;
    cui_vec2 mp = cui_mouse_pos(ctx);
    int active = -1, i, hide_level = 0, visible = 0;
    int level_stack[16], stack_top = 0;
    int hover_item = -1, hover_after = 0;
    int show_flat = shell->outline_flat != 0;
    int readonly = yamd_doc_readonly(frame->doc) ? 1 : 0;
    bool flat_value;

    ensure_outline(shell, frame);
    c = shell->outline_cache;
    if (!c || c->count == 0) {
        shell->outline_visible = 0;
        cui_muted(ctx, shell->outline_job ? YAMD_T("Building outline...") : YAMD_T("No headings"));
        return;
    }
    for (i = 0; i < c->count; i++)
        if (c->items[i].offset <= frame->doc->caret) active = i;

    /* Collapsible tree (default) or a flat list of every heading. */
    flat_value = show_flat != 0;
    if (cui_checkbox_ex(ctx, YAMD_T("Flat"), &flat_value, NULL))
        shell->outline_flat = flat_value ? 1 : 0;
    show_flat = shell->outline_flat != 0;

    memset(&body, 0, sizeof body);
    body.id = "sidebar-body";
    body.width = CUI_FILL;
    body.height = CUI_FILL;
    body.scroll_y = true;
    body.clip = true;
    body.gap = 0;
    body.pad_y = 2;
    cui_box_begin(ctx, &body);
    for (i = 0; i < c->count; i++) {
        yamd_outline_item *item = &c->items[i];
        char shown[260], label[320], fold_id[40];
        cui_box rowbox;
        cui_nav_opts opts;
        const char *title = item->title ? item->title : "";
        int has_children = i + 1 < c->count && c->items[i + 1].level > item->level;
        int collapsed = 0, depth = 0, k;
        cui_id nav_id;
        cui_rect nr;

        /* Tree depth counts ancestor headings with a shallower level, so an
         * H1 -> H3 jump indents one tree level rather than leaving a gap. */
        while (stack_top > 0 && item->level <= level_stack[stack_top - 1]) stack_top--;
        depth = stack_top;
        if (stack_top < (int)(sizeof level_stack / sizeof level_stack[0]))
            level_stack[stack_top++] = item->level;

        if (!show_flat && hide_level > 0 && item->level > hide_level) continue;
        if (!show_flat && hide_level > 0 && item->level <= hide_level) hide_level = 0;
        if (!show_flat && has_children) collapsed = outline_is_collapsed(shell, c, i);
        display_sanitize(title, shown, sizeof shown);
        if (!shown[0]) snprintf(shown, sizeof shown, "%s", YAMD_T("(heading)"));
        snprintf(label, sizeof label, "%s##o%d", shown, i);
        memset(&rowbox, 0, sizeof rowbox);
        rowbox.dir = CUI_ROW;
        rowbox.width = CUI_FILL;
        rowbox.align = CUI_ALIGN_CENTER;
        rowbox.gap = 0;
        rowbox.pad_left = 0.0f;
        cui_box_begin(ctx, &rowbox);
        if (!show_flat) {
            for (k = 0; k < depth; k++) outline_add_guide_line(ctx, i, k);
            if (has_children) {
                cui_button_opts bo;
                memset(&bo, 0, sizeof bo);
                bo.variant = CUI_BUTTON_GHOST;
                bo.size = CUI_SIZE_SM;
                bo.width = CUI_PX(OUTLINE_INDENT_STEP);
                bo.height = CUI_PX(22);
                bo.tooltip = collapsed ? YAMD_T("Expand") : YAMD_T("Collapse");
                snprintf(fold_id, sizeof fold_id, "###fold%d", i);
                if (cui_icon_button_id_ex(ctx, fold_id,
                                          collapsed ? CUI_ICON_CHEVRON_RIGHT : CUI_ICON_CHEVRON_DOWN,
                                          &bo)) {
                    outline_set_collapsed(shell, c, i, !collapsed);
                    collapsed = outline_is_collapsed(shell, c, i);
                }
            } else {
                cui_box spacer;
                memset(&spacer, 0, sizeof spacer);
                spacer.width = CUI_PX(OUTLINE_INDENT_STEP);
                spacer.height = CUI_PX(OUTLINE_ROW_HEIGHT);
                cui_box_begin(ctx, &spacer);
                cui_box_end(ctx);
            }
        }
        memset(&opts, 0, sizeof opts);
        opts.group = "outline";
        opts.selected = i == active;
        if (cui_nav_item_ex(ctx, label, &opts)) {
            /* A drag release over a row must not also jump to it. */
            if (!shell->outline_drag_active) {
                shell->outline_jump_pending = 1;
                shell->outline_jump_offset = item->offset;
            }
        }
        nav_id = cui_make_id(ctx, label) ^ 0x4A570005u;
        nr = cui_get_rect(ctx, nav_id);
        if (nr.w > 0.0f && nr.h > 0.0f && mp.x >= nr.x && mp.x <= nr.x + nr.w &&
            mp.y >= nr.y && mp.y <= nr.y + nr.h) {
            hover_item = i;
            hover_after = mp.y > nr.y + nr.h * 0.5f;
        }
        cui_box_end(ctx);
        visible++;
        if (!show_flat && collapsed) hide_level = item->level;
    }
    cui_box_end(ctx);
    shell->outline_visible = visible;
    if (!readonly) {
        outline_handle_drag(shell, ctx, c, frame, hover_item, hover_after);
    } else if (shell->outline_drag_press >= 0) {
        shell->outline_drag_press = -1;
        shell->outline_drag_from = -1;
        shell->outline_drag_active = 0;
    }
}

static int build_tree_row(yamd_shell *shell, yamd_ui *ui, yamd_workspace *ws, int idx,
                          const char *active_path) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_ws_entry *entry = &ws->entries[idx];
    char shown[240], label[1400];
    cui_tree_opts to;
    bool open = entry->expanded != 0;
    bool was = open;
    bool body;
    int end;

    snprintf(shown, sizeof shown, "%.200s", entry->name ? entry->name : "");
    display_sanitize(shown, label, sizeof label);
    {
        char key[1200];
        display_sanitize(entry->rel ? entry->rel : "", key, sizeof key);
        {
            size_t used = strlen(label);
            snprintf(label + used, sizeof label - used, "##t%s", key);
        }
    }
    memset(&to, 0, sizeof to);
    to.leaf = entry->is_dir ? false : true;
    to.selected = (!entry->is_dir && active_path && active_path[0] &&
                   strcmp(entry->path, active_path) == 0);
    body = cui_tree_begin(ctx, label, &open, &to);
    if ((int)open != (int)was) {
        entry->expanded = open ? 1 : 0;
        yamd_workspace_set_expanded(ws, entry->rel, entry->expanded);
    }
    if (cui_tree_clicked(ctx)) {
        snprintf(shell->file_selected_path, sizeof shell->file_selected_path, "%s",
                 entry->path);
        if (!entry->is_dir) {
            shell->file_open_pending = 1;
            snprintf(shell->file_open_path, sizeof shell->file_open_path, "%s", entry->path);
            shell->file_open_offset = 0;
            shell->file_open_has_offset = 0;
        }
    }
    end = entry->subtree_end;
    if (body) {
        int i = idx + 1;
        while (i < end && i < ws->count) {
            int next = build_tree_row(shell, ui, ws, i, active_path);
            i = next > i ? next : i + 1;
        }
        cui_tree_end(ctx);
    }
    return end > idx ? end : idx + 1;
}

static void build_file_controls(yamd_shell *shell, yamd_ui *ui, yamd_workspace *ws) {
    const char *sort_labels[4] = { YAMD_T("Natural"), YAMD_T("Name"), YAMD_T("Modified"),
                                   YAMD_T("Created") };
    cui_ctx *ctx = yamd_ui_ctx(ui);
    int sort_idx = (int)ws->sort;
    cui_select_opts so;
    cui_input_opts io;
    cui_box row;
    bool v;
    int ev;

    memset(&so, 0, sizeof so);
    so.width = CUI_FILL;
    if (cui_select_ex(ctx, "sidebar-sort", sort_labels, 4, &sort_idx, &so)) {
        yamd_workspace_set_sort(ws, (yamd_ws_sort)sort_idx);
        shell->workspace_rescan_request = 1;
    }
    memset(&io, 0, sizeof io);
    io.placeholder = YAMD_T("Filter");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    io.clearable = true;
    ev = cui_input_ex(ctx, "sidebar-filter", ws->filter, sizeof ws->filter, &io);
    if (ev & CUI_CHANGED) shell->workspace_rescan_request = 1;

    memset(&row, 0, sizeof row);
    row.dir = CUI_ROW;
    row.width = CUI_FILL;
    row.gap = 8.0f;
    row.align = CUI_ALIGN_CENTER;
    cui_box_begin(ctx, &row);
    v = ws->show_hidden != 0;
    if (cui_checkbox_ex(ctx, YAMD_T("Hidden"), &v, NULL)) {
        yamd_workspace_set_show_hidden(ws, v ? 1 : 0);
        shell->workspace_rescan_request = 1;
    }
    v = ws->show_non_markdown != 0;
    if (cui_checkbox_ex(ctx, YAMD_T("All files"), &v, NULL)) {
        yamd_workspace_set_show_non_markdown(ws, v ? 1 : 0);
        shell->workspace_rescan_request = 1;
    }
    cui_box_end(ctx);
}

static int ws_find_path(yamd_workspace *ws, const char *path) {
    int i;
    if (!ws || !path || !path[0]) return -1;
    for (i = 0; i < ws->count; i++)
        if (ws->entries[i].path && strcmp(ws->entries[i].path, path) == 0) return i;
    return -1;
}

static void fs_request_set(yamd_shell *shell, yamd_fsop_kind kind, const char *target,
                           const char *name) {
    shell->fs_request_pending = 1;
    shell->fs_request_kind = (int)kind;
    snprintf(shell->fs_request_target, sizeof shell->fs_request_target, "%s",
             target ? target : "");
    snprintf(shell->fs_request_name, sizeof shell->fs_request_name, "%s", name ? name : "");
}

/* The entry an action applies to: the selected tree/list entry, else the
 * active document for file actions (not for New). For New the folder is the
 * selected folder, the selected file's folder, or the workspace root. */
static void fs_action_target(yamd_shell *shell, yamd_workspace *ws, const yamd_doc *doc,
                             int want_dir, char *out, size_t cap) {
    int idx = ws ? ws_find_path(ws, shell->file_selected_path) : -1;
    out[0] = '\0';
    if (idx >= 0) {
        const char *p = ws->entries[idx].path;
        if (!want_dir || ws->entries[idx].is_dir) {
            snprintf(out, cap, "%s", p);
            return;
        }
        {
            const char *sep = NULL, *q;
            for (q = p; *q; q++)
                if (*q == '/' || *q == '\\') sep = q;
            if (sep) {
                size_t n = sep == p ? 1 : (size_t)(sep - p);
                if (n >= cap) n = cap - 1;
                memcpy(out, p, n);
                out[n] = '\0';
            } else {
                snprintf(out, cap, ".");
            }
            return;
        }
    }
    if (!want_dir && doc->path && doc->path[0]) {
        snprintf(out, cap, "%s", doc->path);
        return;
    }
    if (ws && ws->root[0]) snprintf(out, cap, "%s", ws->root);
}

static const char *shell_base_name(const char *path) {
    const char *base = path, *p;
    for (p = path; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    return base;
}

static void fs_prompt_open_for(yamd_shell *shell, yamd_workspace *ws, const yamd_doc *doc,
                               yamd_fsop_kind kind) {
    char target[1024];
    fs_action_target(shell, ws, doc, kind != YAMD_FSOP_RENAME, target, sizeof target);
    if (!target[0]) return;
    shell->fs_prompt_kind = (int)kind;
    snprintf(shell->fs_prompt_target, sizeof shell->fs_prompt_target, "%s", target);
    if (kind == YAMD_FSOP_RENAME) {
        snprintf(shell->fs_prompt_title, sizeof shell->fs_prompt_title, "%s", YAMD_T("Rename"));
        snprintf(shell->fs_prompt_value, sizeof shell->fs_prompt_value, "%.200s",
             shell_base_name(target));
    } else {
        snprintf(shell->fs_prompt_title, sizeof shell->fs_prompt_title, "%s",
                 kind == YAMD_FSOP_NEW_FILE ? YAMD_T("New file") : YAMD_T("New folder"));
        shell->fs_prompt_value[0] = '\0';
    }
    shell->fs_prompt_open = true;
    shell->fs_prompt_focus = 1;
}

static int file_action_item(cui_ctx *ctx, const char *label, const char *icon) {
    cui_menu_item_opts opts;
    memset(&opts, 0, sizeof opts);
    opts.icon = icon;
    return cui_menu_item_ex(ctx, label, &opts) ? 1 : 0;
}

static void build_file_actions(yamd_shell *shell, yamd_ui *ui, yamd_workspace *ws,
                               const yamd_doc *doc) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_box row;
    char target[1024];

    memset(&row, 0, sizeof row);
    row.dir = CUI_ROW;
    row.width = CUI_FILL;
    row.gap = 8.0f;
    row.align = CUI_ALIGN_CENTER;
    cui_box_begin(ctx, &row);
    if (cui_button_ex(ctx, YAMD_T("New file"), NULL))
        fs_prompt_open_for(shell, ws, doc, YAMD_FSOP_NEW_FILE);
    if (cui_button_ex(ctx, YAMD_T("New folder"), NULL))
        fs_prompt_open_for(shell, ws, doc, YAMD_FSOP_NEW_FOLDER);
    if (cui_menu_begin(ctx, YAMD_T("Actions"), NULL)) {
        if (file_action_item(ctx, YAMD_T("Rename..."), CUI_ICON_PENCIL))
            fs_prompt_open_for(shell, ws, doc, YAMD_FSOP_RENAME);
        if (file_action_item(ctx, YAMD_T("Duplicate"), CUI_ICON_COPY)) {
            fs_action_target(shell, ws, doc, 0, target, sizeof target);
            if (target[0]) fs_request_set(shell, YAMD_FSOP_DUPLICATE, target, "");
        }
        if (file_action_item(ctx, YAMD_T("Move to Trash"), CUI_ICON_TRASH_2)) {
            fs_action_target(shell, ws, doc, 0, target, sizeof target);
            if (target[0]) fs_request_set(shell, YAMD_FSOP_TRASH, target, "");
        }
        cui_menu_separator(ctx);
        if (file_action_item(ctx, YAMD_T("Copy path"), CUI_ICON_CLIPBOARD)) {
            fs_action_target(shell, ws, doc, 0, target, sizeof target);
            if (target[0]) fs_request_set(shell, YAMD_FSOP_COPY_PATH, target, "");
        }
        if (file_action_item(ctx, YAMD_T("Reveal in file manager"), CUI_ICON_FOLDER_OPEN)) {
            fs_action_target(shell, ws, doc, 0, target, sizeof target);
            if (target[0]) fs_request_set(shell, YAMD_FSOP_REVEAL, target, "");
        }
        if (file_action_item(ctx, YAMD_T("Open in new window"), CUI_ICON_EXTERNAL_LINK)) {
            fs_action_target(shell, ws, doc, 0, target, sizeof target);
            if (target[0]) fs_request_set(shell, YAMD_FSOP_NEW_WINDOW, target, "");
        }
        cui_menu_separator(ctx);
        if (file_action_item(ctx, YAMD_T("Undo last file operation"), CUI_ICON_UNDO_2))
            fs_request_set(shell, YAMD_FSOP_UNDO, "", "");
        cui_menu_end(ctx);
    }
    cui_box_end(ctx);
}

static void build_file_panel(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame,
                             int tree) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_workspace *ws = frame->workspace;
    cui_box listbox;
    int i, shown = 0;
    const char *active_path = frame->doc->path;

    if (!ws) {
        cui_muted(ctx, YAMD_T("No folder open"));
        return;
    }
    build_file_controls(shell, ui, ws);
    if (!ws->root[0]) {
        cui_muted(ctx, YAMD_T("No folder open"));
        return;
    }
    build_file_actions(shell, ui, ws, frame->doc);
    memset(&listbox, 0, sizeof listbox);
    listbox.id = "sidebar-list";
    listbox.width = CUI_FILL;
    listbox.height = CUI_FILL;
    listbox.gap = 2.0f;
    listbox.scroll_y = true;
    listbox.clip = true;
    listbox.pad_y = 2.0f;
    cui_box_begin(ctx, &listbox);
    if (tree) {
        i = 0;
        while (i < ws->count) {
            int next = build_tree_row(shell, ui, ws, i, active_path);
            shown++;
            i = next > i ? next : i + 1;
        }
    } else {
        for (i = 0; i < ws->count; i++) {
            if (ws->entries[i].depth != 0 || ws->entries[i].is_dir) continue;
            (void)build_tree_row(shell, ui, ws, i, active_path);
            shown++;
        }
    }
    if (shown == 0) cui_muted(ctx, YAMD_T("No matching files"));
    cui_box_end(ctx);
}

static int search_results_clicked(yamd_shell *shell, yamd_search_file *f, yamd_search_match *m) {
    shell->file_open_pending = 1;
    snprintf(shell->file_open_path, sizeof shell->file_open_path, "%s", f->path);
    shell->file_open_offset = m->offset;
    shell->file_open_has_offset = 1;
    return 1;
}

static const char *bl_base(const char *p) {
    const char *a = strrchr(p ? p : "", '/');
    const char *b = strrchr(p ? p : "", '\\');
    const char *r = a > b ? a : b;
    return r ? r + 1 : (p ? p : "");
}

static void build_backlinks_panel(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    const yamd_backlinks_view *v = frame ? frame->backlinks : NULL;
    int i;
    if (!v || !v->doc_label || !v->doc_label[0]) {
        cui_label(ctx, YAMD_T("Open a saved file to see backlinks"));
        return;
    }
    cui_label(ctx, v->doc_label);
    if (v->loading) cui_label(ctx, YAMD_T("Updating..."));
    if (cui_button(ctx, YAMD_T("Refresh"), .full_width = true)) shell->backlink_refresh_request = 1;
    if (v->total_count == 0) {
        if (!v->loading) cui_label(ctx, YAMD_T("No backlinks found"));
        return;
    }
    for (i = 0; i < v->count; i++) {
        char label[320], sub[320];
        const struct yamd_backlink_item *it = &v->items[i];
        snprintf(label, sizeof label, "%s ##bl-%d", bl_base(it->source_abs_path), i);
        if (cui_button(ctx, label, .full_width = true)) shell->backlink_jump_request = i + 1;
        if (it->target_fragment && it->target_fragment[0])
            snprintf(sub, sizeof sub, "L%zu → #%s %s", it->line_number,
                     it->target_fragment, it->link_text ? it->link_text : "");
        else
            snprintf(sub, sizeof sub, "L%zu %s", it->line_number,
                     it->link_text ? it->link_text : "");
        yamd_ui_record_text(ui, sub, strlen(sub), 0.0f, 0.0f, 12.0f);
        cui_muted(ctx, sub);
    }
    if (v->total_count > v->count) cui_muted(ctx, YAMD_T("Showing first 5000 results"));
}


static void build_search_panel(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_search_panel *sp = shell_search_panel_get(shell);
    const char *root = frame->workspace ? frame->workspace->root : "";
    cui_input_opts io;
    cui_box row, listbox;
    int flags;
    bool v;
    int need = 0, fi, mi;

    if (!sp) {
        cui_muted(ctx, YAMD_T("Search is unavailable"));
        return;
    }
    memset(&io, 0, sizeof io);
    io.placeholder = YAMD_T("Search files");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    flags = cui_search_ex(ctx, "sidebar-search", sp->query, sizeof sp->query, &io);
    if (flags & (CUI_CHANGED | CUI_SUBMITTED)) need = 1;

    memset(&row, 0, sizeof row);
    row.dir = CUI_ROW;
    row.width = CUI_FILL;
    row.gap = 8.0f;
    row.align = CUI_ALIGN_CENTER;
    cui_box_begin(ctx, &row);
    v = sp->case_sensitive != 0;
    if (cui_checkbox_ex(ctx, YAMD_T("Case sensitive"), &v, NULL)) {
        sp->case_sensitive = v ? 1 : 0;
        need = 1;
    }
    v = sp->whole_word != 0;
    if (cui_checkbox_ex(ctx, YAMD_T("Whole word"), &v, NULL)) {
        sp->whole_word = v ? 1 : 0;
        need = 1;
    }
    cui_box_end(ctx);
    if (!sp->req_valid || strcmp(sp->req_root, root ? root : "") != 0 ||
        strcmp(sp->req_query, sp->query) != 0 ||
        sp->req_case != (sp->case_sensitive ? 1 : 0) ||
        sp->req_whole != (sp->whole_word ? 1 : 0))
        need = 1;
    if (need) search_panel_run(shell, sp, root);

    if (!sp->query[0]) {
        cui_muted(ctx, YAMD_T("Type to search files"));
        return;
    }
    if (sp->searching && sp->results.file_count == 0) {
        cui_muted(ctx, YAMD_T("Searching..."));
        return;
    }
    if (sp->results.total == 0) {
        cui_muted(ctx, sp->root[0] ? YAMD_T("No matches") : YAMD_T("No folder open"));
        return;
    }
    {
        char summary[128];
        snprintf(summary, sizeof summary, YAMD_T("%d matches in %d files%s"), sp->results.total,
                 sp->results.file_count, sp->results.truncated ? YAMD_T(" (more)") : "");
        cui_muted(ctx, summary);
    }
    memset(&listbox, 0, sizeof listbox);
    listbox.id = "sidebar-list";
    listbox.width = CUI_FILL;
    listbox.height = CUI_FILL;
    listbox.gap = 2.0f;
    listbox.scroll_y = true;
    listbox.clip = true;
    listbox.pad_y = 2.0f;
    cui_box_begin(ctx, &listbox);
    for (fi = 0; fi < sp->results.file_count; fi++) {
        yamd_search_file *f = &sp->results.files[fi];
        char header[320];
        display_sanitize(f->rel ? f->rel : f->path, header, sizeof header - 24);
        {
            size_t n = strlen(header);
            snprintf(header + n, sizeof header - n, " (%d)", f->count);
        }
        cui_nav_section(ctx, header);
        for (mi = 0; mi < f->count; mi++) {
            yamd_search_match *m = &f->matches[mi];
            char shown[260], label[320], sub[512];
            cui_list_item_opts lo;
            const char *snippet = m->line_text ? m->line_text : "";
            display_sanitize(snippet, shown, sizeof shown);
            if (!shown[0]) snprintf(shown, sizeof shown, "%s", YAMD_T("(blank)"));
            snprintf(label, sizeof label, "%s##m%d_%d", shown, fi, mi);
            display_sanitize(f->rel ? f->rel : f->path, sub, sizeof sub - 24);
            {
                size_t n = strlen(sub);
                snprintf(sub + n, sizeof sub - n, ":%d", m->line);
            }
            memset(&lo, 0, sizeof lo);
            lo.subtitle = sub;
            if (cui_list_item_ex(ctx, label, &lo)) search_results_clicked(shell, f, m);
        }
    }
    cui_box_end(ctx);
}

/* The sidebar surface itself: one column with the panel nav on top, the
 * selected panel's title below a hairline and that panel's content filling the
 * rest. It fills the pane the split or the overlay gives it and catches clicks
 * in its own rectangle (the opaque overlay does; the split pane does so when the
 * box is drawn with a background). */
static void build_sidebar_contents(yamd_shell *shell, yamd_ui *ui,
                                   const yamd_shell_sidebar *sb,
                                   const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_box box;
    int panel = sb->panel, i;

    if (panel < YAMD_SIDEBAR_OUTLINE || panel > YAMD_SIDEBAR_BACKLINKS)
        panel = YAMD_SIDEBAR_OUTLINE;
    memset(&box, 0, sizeof box);
    box.id = "sidebar";
    box.width = CUI_FILL;
    box.height = CUI_FILL;
    box.bg = CUI_COLOR_SURFACE;
    box.pad = 12.0f;
    box.gap = 6.0f;
    box.clip = true;
    cui_box_begin(ctx, &box);
    cui_nav_section(ctx, YAMD_T("Panels"));
    for (i = 0; i < 5; i++) {
        cui_nav_opts opts;
        memset(&opts, 0, sizeof opts);
        opts.group = "sidebar";
        opts.selected = i == panel;
        if (cui_nav_item_ex(ctx, YAMD_T(k_sidebar_titles[i]), &opts))
            shell->sidebar_panel_request = i;
    }
    cui_separator(ctx);
    cui_nav_section(ctx, YAMD_T(k_sidebar_titles[panel]));
    switch (panel) {
    case YAMD_SIDEBAR_OUTLINE: build_outline_panel(shell, ui, frame); break;
    case YAMD_SIDEBAR_FILES: build_file_panel(shell, ui, frame, 0); break;
    case YAMD_SIDEBAR_TREE: build_file_panel(shell, ui, frame, 1); break;
    case YAMD_SIDEBAR_SEARCH: build_search_panel(shell, ui, frame); break;
    case YAMD_SIDEBAR_BACKLINKS: build_backlinks_panel(shell, ui, frame); break;
    default: break;
    }
    cui_box_end(ctx);
}

/* The narrow-window sidebar (docs/03 §3.2): under 900 points it covers the
 * canvas instead of shrinking it. It sits in a transparent overlay over the
 * canvas rectangle with a transparent-background split inside: the first pane
 * holds the sidebar and catches clicks in its own rectangle (including blank
 * space), while the empty second pane lets clicks beside the sidebar reach the
 * canvas underneath. CUI's divider keeps the width draggable in both modes.
 * The canvas rectangle is last layout's; the first frame of a restored sidebar
 * falls back to the window, and the next frame has the real rectangle. */
static void build_sidebar_overlay(yamd_shell *shell, yamd_ui *ui,
                                  const yamd_shell_sidebar *sb, uint32_t canvas_id,
                                  float viewport_w, float viewport_h,
                                  const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_overlay_opts opts;
    cui_split_opts split_opts;
    float *ratio = sb->ratio ? sb->ratio : &shell->sidebar_ratio_fallback;
    cui_rect cr = cui_get_rect(ctx, (cui_id)canvas_id);
    float x = 0.0f, y = 0.0f, w = viewport_w, h = viewport_h;

    if (cr.w > 0.0f && cr.h > 0.0f) {
        x = cr.x;
        y = cr.y;
        w = cr.w;
        h = cr.h;
    }
    memset(&opts, 0, sizeof opts);
    opts.transparent = true;
    cui_overlay_begin(ctx, "sidebar-overlay", x, y, w, h, &opts);
    memset(&split_opts, 0, sizeof split_opts);
    split_opts.min_first = 160.0f;
    split_opts.min_second = 320.0f;
    split_opts.first_hit_opaque = true;
    cui_split_begin(ctx, "sidebar-overlay-split", ratio, &split_opts);
    build_sidebar_contents(shell, ui, sb, frame);
    cui_split_next(ctx);
    /* The second pane is deliberately empty: it paints nothing and records no
     * hit, so the canvas below keeps clicks beside the sidebar. */
    cui_split_end(ctx);
    cui_overlay_end(ctx);
}

/* The close-unsaved dialog from docs/03 §3.9.12: three choices in the order
 * the spec lists them. An Esc/outside dismissal closes the modal without a
 * choice; reporting CANCEL here is what lets the app clear its pending tab.
 *
 * Called every frame, not only while the prompt is open: CUI needs the frame
 * after a button closes the modal to hand focus back to the opener and to
 * reset its modal state. Skipping it leaves the focus on a button that no
 * longer exists, so reopening the prompt would start Tab from the wrong place. */
static void build_close_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts button;

    memset(&opts, 0, sizeof opts);
    opts.width = 480;
    opts.no_close_button = true;
    opts.description = YAMD_T("This document has unsaved changes. Save them before closing?");
    if (!cui_dialog_begin(ctx, shell->close_prompt_for_window ? YAMD_T("Close Window") : YAMD_T("Close Tab"),
                          &shell->close_prompt_open, &opts))
        return;
    if (!shell->close_prompt_open && shell->close_choice == YAMD_CLOSE_NONE)
        shell->close_choice = YAMD_CLOSE_CANCEL;
    cui_dialog_footer_begin(ctx);
    memset(&button, 0, sizeof button);
    button.variant = CUI_BUTTON_PRIMARY;
    if (cui_button_ex(ctx, YAMD_T("Save"), &button)) {
        shell->close_choice = YAMD_CLOSE_SAVE;
        shell->close_prompt_open = false;
    }
    memset(&button, 0, sizeof button);
    if (cui_button_ex(ctx, YAMD_T("Don't Save"), &button)) {
        shell->close_choice = YAMD_CLOSE_DISCARD;
        shell->close_prompt_open = false;
    }
    memset(&button, 0, sizeof button);
    if (cui_button_ex(ctx, YAMD_T("Cancel"), &button)) {
        shell->close_choice = YAMD_CLOSE_CANCEL;
        shell->close_prompt_open = false;
    }
    cui_dialog_footer_end(ctx);
    cui_dialog_end(ctx);
}

/* ---- quick open (Ctrl+P, docs/03 §3.7, FR-FILE-017) ---------------------- */

typedef struct yamd_quick_item {
    char *path;
    char *rel;
} yamd_quick_item;

typedef struct yamd_quick_index {
    yamd_quick_item *items;
    int count;
    int cap;
    int *order;      /* matching item indices for the current query, best first */
    int *scores;
    int order_cap;
} yamd_quick_index;

static void quick_index_destroy(struct yamd_quick_index *qi) {
    int i;
    if (!qi) return;
    for (i = 0; i < qi->count; i++) {
        free(qi->items[i].path);
        free(qi->items[i].rel);
    }
    free(qi->items);
    free(qi->order);
    free(qi->scores);
    free(qi);
}

static void shell_quick_index_free(yamd_shell *shell) {
    if (!shell || !shell->quick_index) return;
    quick_index_destroy(shell->quick_index);
    shell->quick_index = NULL;
}

static int quick_open_visit(void *user, const char *path, const char *rel) {
    yamd_quick_index *qi = (yamd_quick_index *)user;
    char *p, *r;
    if (qi->count >= 10000) return 0;
    if (qi->count >= qi->cap) {
        int nc = qi->cap ? qi->cap * 2 : 64;
        yamd_quick_item *ni = (yamd_quick_item *)realloc(qi->items, sizeof *ni * (size_t)nc);
        if (!ni) return 1;
        qi->items = ni;
        qi->cap = nc;
    }
    p = (char *)malloc(strlen(path) + 1);
    r = (char *)malloc(strlen(rel) + 1);
    if (!p || !r) {
        free(p);
        free(r);
        return 1;
    }
    memcpy(p, path, strlen(path) + 1);
    memcpy(r, rel, strlen(rel) + 1);
    qi->items[qi->count].path = p;
    qi->items[qi->count].rel = r;
    qi->count++;
    return 1;
}

/* ---- background jobs for search and quick open --------------------------- */

static struct yamd_shell_job *shell_job_new(int kind) {
    struct yamd_shell_job *job = (struct yamd_shell_job *)calloc(1, sizeof *job);
    if (!job) return NULL;
    job->kind = kind;
    if (kind == 1) yamd_search_results_init(&job->results);
    return job;
}

static void shell_job_free(struct yamd_shell_job *job) {
    if (!job) return;
    if (job->kind == 1) yamd_search_results_free(&job->results);
    quick_index_destroy(job->qi);
    free(job->text);
    if (job->outline) {
        outline_cache_clear(job->outline);
        free(job->outline);
    }
    free(job);
}

static void shell_search_work(void *user) {
    struct yamd_shell_job *job = (struct yamd_shell_job *)user;
    if (job->cancelled) return;
    (void)yamd_search_run_interruptible(job->root, job->query, job->case_sensitive,
                                        job->whole_word, &job->results, &job->cancelled);
}

static int quick_walk_visit(void *user, const char *path, const char *rel) {
    struct yamd_shell_job *job = (struct yamd_shell_job *)user;
    if (job->cancelled) return 0;
    return quick_open_visit(job->qi, path, rel);
}

static void shell_quick_work(void *user) {
    struct yamd_shell_job *job = (struct yamd_shell_job *)user;
    if (job->cancelled || !job->qi || !job->root[0]) return;
    (void)yamd_workspace_walk_markdown(job->root, quick_walk_visit, job);
}

static void shell_tasks_poll(yamd_shell *shell) {
    void *user;
    if (!shell) return;
    if (shell->tasks) {
        while (yamd_task_queue_poll(shell->tasks, &user)) {
            struct yamd_shell_job *job = (struct yamd_shell_job *)user;
            if (job->kind == 1) {
                if (job == shell->search_job) {
                    shell->search_job = NULL;
                    shell->search_pending = 0;
                    if (!job->cancelled && shell->search_panel) {
                        yamd_search_panel *sp = shell->search_panel;
                        yamd_search_results_free(&sp->results);
                        sp->results = job->results;
                        yamd_search_results_init(&job->results);
                        sp->searching = 0;
                        shell->search_files = sp->results.file_count;
                        shell->search_matches = sp->results.total;
                    }
                }
            } else if (job->kind == 2) {
                if (job == shell->quick_job) {
                    shell->quick_job = NULL;
                    shell->quick_pending = 0;
                    if (!job->cancelled && job->qi &&
                        strcmp(job->root, shell->quick_req_root) == 0) {
                        shell_quick_index_free(shell);
                        shell->quick_index = job->qi;
                        job->qi = NULL;
                        snprintf(shell->quick_open_root, sizeof shell->quick_open_root, "%s",
                                 job->root);
                        shell->quick_open_built = 1;
                    }
                }
            }
            shell_job_free(job);
        }
    }
    if (shell->outline_tasks) {
        while (yamd_task_queue_poll(shell->outline_tasks, &user)) {
            struct yamd_shell_job *job = (struct yamd_shell_job *)user;
            if (job->kind == 3 && job == shell->outline_job) {
                shell->outline_job = NULL;
                if (!job->cancelled && job->outline) {
                    if (!shell->outline_cache)
                        shell->outline_cache =
                            (yamd_outline_cache *)calloc(1, sizeof *shell->outline_cache);
                    if (shell->outline_cache) {
                        outline_cache_move(shell->outline_cache, job->outline);
                        shell->outline_count = shell->outline_cache->count;
                        outline_collapse_prune(shell, shell->outline_cache);
                    }
                }
            }
            shell_job_free(job);
        }
    }
}

void yamd_shell_wait_idle(yamd_shell *shell) {
    if (!shell) return;
    if (shell->tasks) (void)yamd_task_queue_wait_idle(shell->tasks);
    if (shell->outline_tasks) (void)yamd_task_queue_wait_idle(shell->outline_tasks);
}

static void shell_tasks_shutdown(yamd_shell *shell) {
    void *user;
    if (!shell) return;
    if (shell->search_job) {
        shell->search_job->cancelled = 1;
        shell->search_job = NULL;
    }
    if (shell->quick_job) {
        shell->quick_job->cancelled = 1;
        shell->quick_job = NULL;
    }
    if (shell->outline_job) {
        shell->outline_job->cancelled = 1;
        shell->outline_job = NULL;
    }
    if (shell->tasks) {
        (void)yamd_task_queue_wait_idle(shell->tasks);
        while (yamd_task_queue_poll(shell->tasks, &user)) {
            struct yamd_shell_job *job = (struct yamd_shell_job *)user;
            shell_job_free(job);
        }
        yamd_task_queue_free(shell->tasks);
        shell->tasks = NULL;
    }
    if (shell->outline_tasks) {
        (void)yamd_task_queue_wait_idle(shell->outline_tasks);
        while (yamd_task_queue_poll(shell->outline_tasks, &user)) {
            struct yamd_shell_job *job = (struct yamd_shell_job *)user;
            shell_job_free(job);
        }
        yamd_task_queue_free(shell->outline_tasks);
        shell->outline_tasks = NULL;
    }
    shell->search_pending = 0;
    shell->quick_pending = 0;
}

/* Ensures the file index for `root` is (or is being) built on the worker: a
 * cached index for the same folder is reused until the dialog reopens; a
 * superseded job is cancelled and dropped. Without a worker or memory the
 * index is built synchronously. */
static void quick_open_ensure(yamd_shell *shell, const char *root) {
    const char *want = root ? root : "";
    struct yamd_shell_job *job;
    snprintf(shell->quick_req_root, sizeof shell->quick_req_root, "%s", want);
    if (shell->quick_index && shell->quick_open_built &&
        strcmp(shell->quick_open_root, want) == 0)
        return;
    if (shell->quick_pending && shell->quick_job && strcmp(shell->quick_job->root, want) == 0)
        return;
    if (shell->quick_job) {
        shell->quick_job->cancelled = 1;
        shell->quick_job = NULL;
    }
    shell->quick_pending = 0;
    shell_quick_index_free(shell);
    shell->quick_open_built = 0;
    shell->quick_open_root[0] = '\0';
    shell->quick_open_match_count = 0;
    if (!want[0]) {
        shell->quick_open_built = 1;
        return;
    }
    if (!shell->tasks) shell->tasks = yamd_task_queue_new();
    job = shell_job_new(2);
    if (job) job->qi = (yamd_quick_index *)calloc(1, sizeof *job->qi);
    if (!job || !job->qi) {
        shell_job_free(job);
        job = NULL;
        shell->quick_index = (yamd_quick_index *)calloc(1, sizeof *shell->quick_index);
        if (shell->quick_index)
            (void)yamd_workspace_walk_markdown(want, quick_open_visit, shell->quick_index);
        snprintf(shell->quick_open_root, sizeof shell->quick_open_root, "%s", want);
        shell->quick_open_built = 1;
        return;
    }
    snprintf(job->root, sizeof job->root, "%s", want);
    if (!shell->tasks || !yamd_task_queue_submit(shell->tasks, shell_quick_work, job)) {
        shell->quick_index = job->qi;
        job->qi = NULL;
        shell_job_free(job);
        (void)yamd_workspace_walk_markdown(want, quick_open_visit, shell->quick_index);
        snprintf(shell->quick_open_root, sizeof shell->quick_open_root, "%s", want);
        shell->quick_open_built = 1;
        return;
    }
    shell->quick_job = job;
    shell->quick_pending = 1;
}

/* Filters the index by the query and keeps the matches sorted by score
 * (stable: equal scores keep the walk's name order). At most 100 are kept. */
static void quick_open_filter(yamd_shell *shell) {
    yamd_quick_index *qi = shell->quick_index;
    int i, n = 0;
    const int limit = 100;
    shell->quick_open_match_count = 0;
    if (!qi) return;
    if (qi->order_cap < qi->count + 1) {
        int nc = qi->count + 1;
        int *no = (int *)realloc(qi->order, sizeof *no * (size_t)nc);
        int *ns;
        if (!no) return;
        qi->order = no;
        ns = (int *)realloc(qi->scores, sizeof *ns * (size_t)nc);
        if (!ns) return;
        qi->scores = ns;
        qi->order_cap = nc;
    }
    for (i = 0; i < qi->count && n < limit; i++) {
        int sc = yamd_workspace_fuzzy_score(shell->quick_open_query, qi->items[i].rel);
        int at = n;
        if (sc < 0) continue;
        while (at > 0 && qi->scores[at - 1] < sc) {
            qi->order[at] = qi->order[at - 1];
            qi->scores[at] = qi->scores[at - 1];
            at--;
        }
        qi->order[at] = i;
        qi->scores[at] = sc;
        n++;
    }
    shell->quick_open_match_count = n;
    if (n == 0) shell->quick_open_selected = 0;
    else if (shell->quick_open_selected >= n) shell->quick_open_selected = n - 1;
    else if (shell->quick_open_selected < 0) shell->quick_open_selected = 0;
}

static void quick_open_choose(yamd_shell *shell, const char *path) {
    if (!path || !path[0]) return;
    snprintf(shell->file_open_path, sizeof shell->file_open_path, "%s", path);
    shell->file_open_offset = 0;
    shell->file_open_has_offset = 0;
    shell->file_open_pending = 1;
    shell->quick_open_open = false;
    shell->quick_open_focus = 0;
}

/* The quick-open modal: a query field and the matched files. The frame calls
 * this every frame (like the close dialog) so CUI sees the close edge and
 * returns focus; the index is rebuilt from the folder whenever it opens. */
static void build_quick_open(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_input_opts io;
    cui_box listbox;
    int input_flags = 0;
    int rank;
    char chosen[1024];
    const char *root = frame->workspace ? frame->workspace->root : "";

    memset(&opts, 0, sizeof opts);
    opts.width = 520;
    opts.no_close_button = true;
    if (!cui_dialog_begin(ctx, YAMD_T("Quick Open"), &shell->quick_open_open, &opts))
        return;
    if (!shell->quick_open_open) {
        cui_dialog_end(ctx);
        return;
    }
    quick_open_ensure(shell, root);
    if (shell->quick_open_focus) {
        shell->quick_open_focus = 0;
        cui_focus_id(ctx, cui_make_id(ctx, "quick-open-input"));
    }
    memset(&io, 0, sizeof io);
    io.placeholder = YAMD_T("Search files");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    input_flags = cui_input_ex(ctx, "quick-open-input", shell->quick_open_query,
                               sizeof shell->quick_open_query, &io);
    if (input_flags & CUI_CHANGED) shell->quick_open_selected = 0;
    quick_open_filter(shell);
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE) && shell->quick_open_open)
        shell->quick_open_open = false;
    if (cui_key_pressed(ctx, CUI_KEY_DOWN) && shell->quick_open_match_count > 0) {
        shell->quick_open_selected++;
        if (shell->quick_open_selected >= shell->quick_open_match_count)
            shell->quick_open_selected = 0;
    }
    if (cui_key_pressed(ctx, CUI_KEY_UP) && shell->quick_open_match_count > 0) {
        shell->quick_open_selected--;
        if (shell->quick_open_selected < 0)
            shell->quick_open_selected = shell->quick_open_match_count - 1;
    }
    chosen[0] = '\0';
    if ((input_flags & CUI_SUBMITTED) && shell->quick_open_match_count > 0 &&
        shell->quick_index) {
        int item = shell->quick_index->order[shell->quick_open_selected];
        snprintf(chosen, sizeof chosen, "%s", shell->quick_index->items[item].path);
    }
    if (shell->quick_open_match_count == 0) {
        if (!root[0]) cui_muted(ctx, YAMD_T("No folder open"));
        else if (!shell->quick_index) cui_muted(ctx, YAMD_T("Scanning files..."));
        else if (shell->quick_open_query[0]) cui_muted(ctx, YAMD_T("No matching files"));
        else cui_muted(ctx, YAMD_T("No files in this folder"));
    } else {
        memset(&listbox, 0, sizeof listbox);
        listbox.id = "quick-open-list";
        listbox.width = CUI_FILL;
        listbox.height = CUI_PX(300);
        listbox.gap = 2.0f;
        listbox.scroll_y = true;
        listbox.clip = true;
        listbox.pad_y = 2.0f;
        cui_box_begin(ctx, &listbox);
        for (rank = 0; rank < shell->quick_open_match_count; rank++) {
            int item = shell->quick_index->order[rank];
            const char *rel = shell->quick_index->items[item].rel;
            char shown[520], label[560];
            cui_list_item_opts lo;
            display_sanitize(rel, shown, sizeof shown);
            if (!shown[0]) snprintf(shown, sizeof shown, "%s", YAMD_T("(file)"));
            snprintf(label, sizeof label, "%s##q%d", shown, rank);
            memset(&lo, 0, sizeof lo);
            lo.selected = rank == shell->quick_open_selected;
            if (cui_list_item_ex(ctx, label, &lo))
                snprintf(chosen, sizeof chosen, "%s", shell->quick_index->items[item].path);
        }
        cui_box_end(ctx);
    }
    if (chosen[0]) quick_open_choose(shell, chosen);
    cui_dialog_end(ctx);
}

/* The name prompt for New file / New folder / Rename (FR-FILE-012). Submitted
 * every frame like the other dialogs so CUI resets its modal state and focus
 * when the prompt closes. */
/* FR-CMD-005 command-palette search. Each query term (split on ASCII
 * whitespace) must match all terms (AND); a term may match a localized label,
 * the English catalog label, the kebab-case command name, its spaced form, a
 * small alias table or an ASCII-fuzzy fallback on the English names. Scores
 * rank exact > prefix > substring > alias > fuzzy; ties keep catalog order. */
static const struct {
    yamd_command cmd;
    const char *keys;
} k_palette_aliases[] = {
    { YAMD_CMD_BOLD, "b bold 加粗" },
    { YAMD_CMD_ITALIC, "i italic 斜体" },
    { YAMD_CMD_UNDERLINE, "u underline 下划线" },
    { YAMD_CMD_SAVE, "save 保存" },
    { YAMD_CMD_SAVE_AS, "saveas 另存 另存为" },
    { YAMD_CMD_QUICK_OPEN, "quickopen 快速打开 快速切换" },
    { YAMD_CMD_COMMAND_PALETTE, "palette 命令面板 面板" },
    { YAMD_CMD_PREFERENCES, "settings preferences 设置 偏好 首选项" },
    { YAMD_CMD_TABLE, "biaoge 表格" },
    { YAMD_CMD_TABLE_INSERT_ROW, "insertrow 插入行 插入表格 在下方插入行" },
    { YAMD_CMD_TABLE_INSERT_COL, "insertcol 插入列 在右侧插入列" },
    { YAMD_CMD_TABLE_DELETE_ROW, "deleterow 删除行" },
    { YAMD_CMD_TABLE_DELETE_COL, "deletecol 删除列" },
    { YAMD_CMD_SIDEBAR_BACKLINKS, "backlink backlinks fxl 反向链接" },
    { YAMD_CMD_SIDEBAR_OUTLINE, "大纲" },
    { YAMD_CMD_SIDEBAR_FILES, "files 文件列表" },
    { YAMD_CMD_SIDEBAR_TREE, "tree 文件树" },
    { YAMD_CMD_FIND, "search 查找 搜索" },
    { YAMD_CMD_REPLACE, "替换" },
    { YAMD_CMD_EXPORT, "导出" },
    { YAMD_CMD_UNDO, "撤销" },
    { YAMD_CMD_REDO, "重做 恢复" },
    { YAMD_CMD_CODE_BLOCK, "codeblock 代码块" },
    { YAMD_CMD_HEADING_1, "h1 heading1 标题1 一级标题" },
    { YAMD_CMD_SOURCE_MODE, "源码 源码模式" },
    { YAMD_CMD_READ_ONLY, "readonly 只读" },
    { YAMD_CMD_LINK, "链接" }
};

/* Case-insensitive ASCII search; non-ASCII UTF-8 bytes compare exactly. */
static int palette_find_ci(const char *text, const char *needle) {
    size_t tl, ql, i, j;
    if (!text || !needle) return -1;
    ql = strlen(needle);
    if (ql == 0) return 0;
    tl = strlen(text);
    if (tl < ql) return -1;
    for (i = 0; i + ql <= tl; i++) {
        for (j = 0; j < ql; j++) {
            unsigned char a = (unsigned char)text[i + j];
            unsigned char b = (unsigned char)needle[j];
            if (a >= 'A' && a <= 'Z') a = (unsigned char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (unsigned char)(b - 'A' + 'a');
            if (a != b) break;
        }
        if (j == ql) return (int)i;
    }
    return -1;
}

static int palette_score_string(const char *text, const char *term) {
    int pos;
    if (!text || !term || !term[0] || !text[0]) return -1;
    pos = palette_find_ci(text, term);
    if (pos < 0) return -1;
    if (pos == 0) return strlen(text) == strlen(term) ? 1000 : 800;
    return 600 - (pos > 100 ? 100 : pos);
}

static int palette_alias_score(yamd_command cmd, const char *term) {
    int best = -1;
    size_t i;
    for (i = 0; i < sizeof k_palette_aliases / sizeof k_palette_aliases[0]; i++) {
        const char *p;
        if (k_palette_aliases[i].cmd != cmd) continue;
        p = k_palette_aliases[i].keys;
        while (*p) {
            char token[64];
            size_t len;
            int pos;
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
            len = 0;
            while (p[len] && p[len] != ' ' && p[len] != '\t') len++;
            if (len >= sizeof token) len = sizeof token - 1;
            memcpy(token, p, len);
            token[len] = '\0';
            p += len;
            pos = palette_find_ci(token, term);
            if (pos == 0) {
                if (strlen(token) == strlen(term)) return 780;
                if (best < 760) best = 760;
            } else if (pos > 0) {
                int sc = 600 - (pos > 100 ? 100 : pos);
                if (sc > best) best = sc;
            }
        }
        if (best < 0) {
            int pos = palette_find_ci(k_palette_aliases[i].keys, term);
            if (pos == 0) best = 760;
            else if (pos > 0) best = 600 - (pos > 100 ? 100 : pos);
        }
    }
    return best;
}

static int palette_fuzzy_score(const char *term, const char *text) {
    int s;
    if (!term || !term[0] || !text || !text[0]) return -1;
    s = yamd_workspace_fuzzy_score(term, text);
    if (s < 0) return -1;
    if (s > 199) s = 199;
    return s + 1;
}

static int palette_query_blank(const char *query) {
    if (!query) return 1;
    while (*query == ' ' || *query == '\t') query++;
    return *query == '\0';
}

static int palette_score_entry(const yamd_shell *shell, const yamd_cmd_entry *entry,
                               const char *query) {
    char q[256], terms[16][64], name_space[128];
    const char *name, *localized;
    int nt = 0, total = 0, i;
    char *p;
    (void)shell;
    if (!entry || !query) return -1;
    snprintf(q, sizeof q, "%s", query);
    p = q;
    while (*p) {
        char *start;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        start = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) *p++ = '\0';
        if (nt < 16) snprintf(terms[nt++], sizeof terms[0], "%s", start);
    }
    if (nt == 0) return 0;

    name = yamd_cmd_name(entry->id);
    if (!name) name = "";
    snprintf(name_space, sizeof name_space, "%s", name);
    for (i = 0; name_space[i]; i++)
        if (name_space[i] == '-') name_space[i] = ' ';
    localized = YAMD_T(entry->label);

    for (i = 0; i < nt; i++) {
        int best = -1, sc;
        sc = palette_score_string(localized, terms[i]);
        if (sc > best) best = sc;
        if (entry->label && entry->label != localized) {
            sc = palette_score_string(entry->label, terms[i]);
            if (sc > best) best = sc;
        } else if (!localized) {
            sc = palette_score_string(entry->label, terms[i]);
            if (sc > best) best = sc;
        }
        if (name[0]) {
            sc = palette_score_string(name, terms[i]);
            if (sc > best) best = sc;
        }
        if (name_space[0]) {
            sc = palette_score_string(name_space, terms[i]);
            if (sc > best) best = sc;
        }
        sc = palette_alias_score(entry->id, terms[i]);
        if (sc > best) best = sc;
        if (best < 0) {
            sc = palette_fuzzy_score(terms[i], entry->label);
            if (sc > best) best = sc;
            sc = palette_fuzzy_score(terms[i], name);
            if (sc > best) best = sc;
            sc = palette_fuzzy_score(terms[i], name_space);
            if (sc > best) best = sc;
        }
        if (best < 0) return -1;
        total += best;
    }
    return total;
}

/* Fills out_ids (capacity YAMD_CMD_COUNT) with every command-table row except
 * the palette itself. Blank queries keep catalog order; otherwise candidates
 * are ranked by score with stable original-index tie-breaks. */
static int palette_collect(const yamd_shell *shell, const yamd_ui *ui,
                           const yamd_doc *doc, int *out_ids) {
    struct palette_cand {
        yamd_command id;
        int idx;
        int score;
    };
    struct palette_cand cand[YAMD_CMD_COUNT];
    int n = 0, i, j, blank;
    (void)ui;
    (void)doc;
    if (!shell || !out_ids) return 0;
    blank = palette_query_blank(shell->palette_query);
    for (i = 0; i < (int)yamd_cmd_table_count && n < (int)YAMD_CMD_COUNT; i++) {
        const yamd_cmd_entry *entry = &yamd_cmd_table[i];
        int score;
        if (entry->id == YAMD_CMD_COMMAND_PALETTE) continue;
        if (blank) {
            out_ids[n++] = (int)entry->id;
            continue;
        }
        score = palette_score_entry(shell, entry, shell->palette_query);
        if (score < 0) continue;
        cand[n].id = entry->id;
        cand[n].idx = i;
        cand[n].score = score;
        n++;
    }
    if (blank) return n;
    for (i = 1; i < n; i++) {
        struct palette_cand key = cand[i];
        j = i;
        while (j > 0 && (cand[j - 1].score < key.score ||
                         (cand[j - 1].score == key.score && cand[j - 1].idx > key.idx))) {
            cand[j] = cand[j - 1];
            j--;
        }
        cand[j] = key;
    }
    for (i = 0; i < n; i++) out_ids[i] = (int)cand[i].id;
    return n;
}

static const yamd_cmd_entry *palette_result_entry(const yamd_shell *shell, int idx) {
    if (!shell || idx < 0 || idx >= shell->palette_count) return NULL;
    return yamd_cmd_find((yamd_command)shell->palette_results[idx]);
}

static int palette_first_enabled(const yamd_shell *shell, const yamd_ui *ui,
                                 const yamd_doc *doc) {
    int i;
    for (i = 0; i < shell->palette_count; i++) {
        const yamd_cmd_entry *entry = palette_result_entry(shell, i);
        if (entry && !cmd_disabled_palette(shell, ui, doc, entry)) return i;
    }
    return 0;
}

static int palette_step_enabled(const yamd_shell *shell, const yamd_ui *ui,
                                const yamd_doc *doc, int from, int dir) {
    int n = shell->palette_count, idx = from, i;
    if (n <= 0) return from;
    for (i = 0; i < n; i++) {
        const yamd_cmd_entry *entry;
        idx = (idx + dir + n) % n;
        entry = palette_result_entry(shell, idx);
        if (entry && !cmd_disabled_palette(shell, ui, doc, entry)) return idx;
    }
    return from;
}

static const char *palette_menu_group_label(yamd_cmd_menu menu) {
    switch (menu) {
    case YAMD_CMD_MENU_FILE: return YAMD_T("File");
    case YAMD_CMD_MENU_EDIT: return YAMD_T("Edit");
    case YAMD_CMD_MENU_VIEW: return YAMD_T("View");
    case YAMD_CMD_MENU_FORMAT: return YAMD_T("Format");
    case YAMD_CMD_MENU_EXPORT: return YAMD_T("Export");
    case YAMD_CMD_MENU_HELP: return YAMD_T("Help");
    default: return NULL;
    }
}

/* FR-CMD-005 full command palette: modal with a focused input, ranked search,
 * localized labels, menu group subtitle, live shortcut labels, disabled rows
 * (skipped by arrows and rejected on submit/click) and Enter/click dispatch.
 * Selecting a row closes the dialog first and returns the command id to the
 * app through the same path as menu commands. */
static yamd_shell_command build_command_palette(yamd_shell *shell, yamd_ui *ui,
                                                const yamd_doc *doc) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts dopts;
    cui_input_opts iopts;
    yamd_shell_command target = YAMD_CMD_NONE;
    int count = 0, flags = 0, i, opened_focus;

    if (!shell->palette_open) return YAMD_CMD_NONE;
    memset(&dopts, 0, sizeof dopts);
    dopts.width = 560.0f;
    dopts.no_close_button = true;
    if (!cui_dialog_begin(ctx, YAMD_T("Command Palette"), &shell->palette_open, &dopts))
        return YAMD_CMD_NONE;
    if (!shell->palette_open) {
        cui_dialog_end(ctx);
        return YAMD_CMD_NONE;
    }
    opened_focus = shell->palette_focus;
    if (shell->palette_focus) {
        shell->palette_focus = 0;
        cui_focus_id(ctx, cui_make_id(ctx, "command-palette-input"));
    }
    memset(&iopts, 0, sizeof iopts);
    iopts.placeholder = YAMD_T("Type a command...");
    iopts.size = CUI_SIZE_SM;
    iopts.width = CUI_FILL;
    flags = cui_input_ex(ctx, "command-palette-input", shell->palette_query,
                         sizeof shell->palette_query, &iopts);

    count = palette_collect(shell, ui, doc, shell->palette_results);
    shell->palette_count = count;
    if ((flags & CUI_CHANGED) || opened_focus) {
        shell->palette_selected = palette_first_enabled(shell, ui, doc);
    } else if (count <= 0) {
        shell->palette_selected = 0;
    } else if (shell->palette_selected >= count) {
        shell->palette_selected = count - 1;
    } else if (shell->palette_selected < 0) {
        shell->palette_selected = 0;
    }

    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE) && shell->palette_open) {
        shell->palette_open = false;
        shell->canvas_focus_pending = 1;
    }
    if (shell->palette_open) {
        if (cui_key_pressed(ctx, CUI_KEY_DOWN) && count > 0)
            shell->palette_selected = palette_step_enabled(shell, ui, doc,
                                                           shell->palette_selected, 1);
        if (cui_key_pressed(ctx, CUI_KEY_UP) && count > 0)
            shell->palette_selected = palette_step_enabled(shell, ui, doc,
                                                           shell->palette_selected, -1);
        if ((flags & CUI_SUBMITTED) && count > 0) {
            const yamd_cmd_entry *entry =
                palette_result_entry(shell, shell->palette_selected);
            if (entry && !cmd_disabled_palette(shell, ui, doc, entry)) {
                target = entry->id;
                shell->palette_open = false;
                shell->canvas_focus_pending = 1;
            }
        }
        if (shell->palette_open) {
            if (count == 0) {
                cui_muted(ctx, YAMD_T("No matching commands"));
            } else {
                cui_box bo;
                cui_id sel_row_id = 0;
                memset(&bo, 0, sizeof bo);
                bo.id = "command-palette-list";
                bo.width = CUI_FILL;
                bo.height = CUI_PX(300);
                bo.gap = 2.0f;
                bo.scroll_y = true;
                bo.clip = true;
                bo.pad_y = 2.0f;
                cui_box_begin(ctx, &bo);
                for (i = 0; i < count; i++) {
                    const yamd_cmd_entry *entry = palette_result_entry(shell, i);
                    const char *label;
                    const char *shortcut = NULL;
                    const char *group;
                    char shortcut_buf[40];
                    char row_label[320];
                    char suffix[48];
                    cui_list_item_opts lo;
                    bool clicked, disabled;
                    if (!entry) continue;
                    label = YAMD_T(entry->label);
                    if (!label) label = entry->label;
                    disabled = cmd_disabled_palette(shell, ui, doc, entry) != 0;
                    if (yamd_shell_palette_shortcut_text(shell, entry->id, shortcut_buf,
                                                         sizeof shortcut_buf))
                        shortcut = shortcut_buf;
                    group = palette_menu_group_label(entry->menu);
                    snprintf(suffix, sizeof suffix, "###pal-%d", i);
                    snprintf(row_label, sizeof row_label, "%s%s%s",
                             cmd_checked(shell, doc, entry) ? "[x] " : "", label, suffix);
                    memset(&lo, 0, sizeof lo);
                    lo.selected = (i == shell->palette_selected);
                    lo.trailing = shortcut;
                    lo.subtitle = group;
                    if (i == shell->palette_selected)
                        sel_row_id = cui_make_id(ctx, row_label) ^ 0x115E0008u;
                    if (disabled) {
                        /* CUI list items have no disabled skin of their own:
                         * wrap the row in a 45%-opacity box so disabled rows
                         * visibly grey out while keeping the same layout. */
                        cui_box dbox;
                        memset(&dbox, 0, sizeof dbox);
                        dbox.width = CUI_FILL;
                        dbox.opacity = 0.45f;
                        dbox.pad = 0.0f;
                        dbox.gap = 0.0f;
                        cui_box_begin(ctx, &dbox);
                    }
                    cui_push_disabled(ctx, disabled);
                    clicked = cui_list_item_ex(ctx, row_label, &lo);
                    cui_pop_disabled(ctx);
                    if (disabled) cui_box_end(ctx);
                    if (clicked && !disabled) {
                        target = entry->id;
                        shell->palette_open = false;
                        shell->canvas_focus_pending = 1;
                        break;
                    }
                }
                cui_box_end(ctx);
                if (sel_row_id && shell->palette_open)
                    cui_scroll_reveal(ctx, "command-palette-list", sel_row_id);
            }
        }
    }
    cui_dialog_end(ctx);
    return target;
}

static void build_fs_prompt(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_input_opts io;
    int flags;
    bool submit = false;

    memset(&opts, 0, sizeof opts);
    opts.width = 420;
    opts.no_close_button = true;
    if (!cui_dialog_begin(ctx, shell->fs_prompt_title[0] ? shell->fs_prompt_title : YAMD_T("File"),
                          &shell->fs_prompt_open, &opts))
        return;
    if (!shell->fs_prompt_open) {
        cui_dialog_end(ctx);
        return;
    }
    if (shell->fs_prompt_focus) {
        shell->fs_prompt_focus = 0;
        cui_focus_id(ctx, cui_make_id(ctx, "fs-prompt-input"));
    }
    memset(&io, 0, sizeof io);
    io.placeholder = YAMD_T("Name");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    flags = cui_input_ex(ctx, "fs-prompt-input", shell->fs_prompt_value,
                         sizeof shell->fs_prompt_value, &io);
    if (flags & CUI_SUBMITTED) submit = true;
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE) && shell->fs_prompt_open)
        shell->fs_prompt_open = false;
    {
        cui_button_opts cb;
        const char *confirm_label =
            shell->fs_prompt_kind == YAMD_FSOP_RENAME ? YAMD_T("Rename") : YAMD_T("Create");
        memset(&cb, 0, sizeof cb);
        if (cui_button_ex(ctx, YAMD_T("Cancel"), &cb)) shell->fs_prompt_open = false;
        cb.variant = CUI_BUTTON_PRIMARY;
        cb.disabled = shell->fs_prompt_value[0] == '\0';
        if (cui_button_ex(ctx, confirm_label, &cb)) submit = true;
    }
    if (submit && shell->fs_prompt_value[0] && shell->fs_prompt_open) {
        fs_request_set(shell, (yamd_fsop_kind)shell->fs_prompt_kind,
                       shell->fs_prompt_target, shell->fs_prompt_value);
        shell->fs_prompt_open = false;
    }
    cui_dialog_end(ctx);
}

/* Insert Table (FR-TBL-001, Ctrl+T): row and column counts with steppers.
 * Submitted every frame like the other dialogs so CUI resets its modal state
 * and returns focus when it closes. Enter in a field or the Insert button
 * confirms; Esc and Cancel close without inserting. */
static void build_table_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_number_opts no;
    int submit = 0;

    memset(&opts, 0, sizeof opts);
    opts.width = 300;
    opts.no_close_button = true;
    if (!cui_dialog_begin(ctx, YAMD_T("Insert Table"), &shell->table_dialog_open, &opts)) return;
    if (!shell->table_dialog_open) {
        cui_dialog_end(ctx);
        return;
    }
    if (shell->table_dialog_focus) {
        shell->table_dialog_focus = 0;
        cui_focus_id(ctx, cui_make_id(ctx, "table-rows"));
    }
    memset(&no, 0, sizeof no);
    no.label = YAMD_T("Rows");
    no.step = 1;
    no.decimals = 0;
    no.width = CUI_FILL;
    cui_number_ex(ctx, "table-rows", &shell->table_rows, 1, 64, &no);
    memset(&no, 0, sizeof no);
    no.label = YAMD_T("Columns");
    no.step = 1;
    no.decimals = 0;
    no.width = CUI_FILL;
    cui_number_ex(ctx, "table-cols", &shell->table_cols, 1, 32, &no);
    if (cui_key_pressed(ctx, CUI_KEY_ENTER) && shell->table_dialog_open) submit = 1;
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE) && shell->table_dialog_open)
        shell->table_dialog_open = false;
    {
        cui_button_opts cb;
        memset(&cb, 0, sizeof cb);
        if (cui_button_ex(ctx, YAMD_T("Cancel"), &cb)) shell->table_dialog_open = false;
        cb.variant = CUI_BUTTON_PRIMARY;
        if (cui_button_ex(ctx, YAMD_T("Insert"), &cb)) submit = 1;
    }
    if (submit && shell->table_dialog_open) {
        int rows = (int)(shell->table_rows + 0.5);
        int cols = (int)(shell->table_cols + 0.5);
        if (rows < 1) rows = 1;
        if (rows > 64) rows = 64;
        if (cols < 1) cols = 1;
        if (cols > 32) cols = 32;
        shell->table_pending_rows = rows;
        shell->table_pending_cols = cols;
        shell->table_insert_pending = 1;
        shell->table_dialog_open = false;
    }
    cui_dialog_end(ctx);
}

/* Over-limit insertion count dialog (FR-TBL-004): adding rows to a table with
 * 10 or more rows, or columns to one with 6 or more, asks how many to add.
 * The count is clamped to 1..64; confirming hands the target and count to the
 * app, Cancel/Esc adds nothing. */
static void build_table_count_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_number_opts no;
    const char *title = shell->table_count_kind ? YAMD_T("Insert Columns") : YAMD_T("Insert Rows");
    int submit = 0;

    if (!shell->table_count_dialog_open) return;
    memset(&opts, 0, sizeof opts);
    opts.width = 300;
    opts.no_close_button = true;
    if (!cui_dialog_begin(ctx, title, &shell->table_count_dialog_open, &opts)) return;
    if (!shell->table_count_dialog_open) {
        cui_dialog_end(ctx);
        return;
    }
    if (shell->table_count_focus) {
        shell->table_count_focus = 0;
        cui_focus_id(ctx, cui_make_id(ctx, "table-count"));
    }
    memset(&no, 0, sizeof no);
    no.label = shell->table_count_kind ? YAMD_T("Columns to add") : YAMD_T("Rows to add");
    no.step = 1;
    no.decimals = 0;
    no.width = CUI_FILL;
    cui_number_ex(ctx, "table-count", &shell->table_count_value, 1, 64, &no);
    if (cui_key_pressed(ctx, CUI_KEY_ENTER) && shell->table_count_dialog_open) submit = 1;
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE) && shell->table_count_dialog_open)
        shell->table_count_dialog_open = false;
    {
        cui_button_opts cb;
        memset(&cb, 0, sizeof cb);
        if (cui_button_ex(ctx, YAMD_T("Cancel"), &cb)) shell->table_count_dialog_open = false;
        cb.variant = CUI_BUTTON_PRIMARY;
        if (cui_button_ex(ctx, YAMD_T("Insert"), &cb)) submit = 1;
    }
    if (submit && shell->table_count_dialog_open) {
        int count = (int)(shell->table_count_value + 0.5);
        if (count < 1) count = 1;
        if (count > 64) count = 64;
        shell->table_count_pending = 1;
        shell->table_count_pending_kind = shell->table_count_kind;
        shell->table_count_pending_count = count;
        shell->table_count_pending_start = shell->table_count_start;
        shell->table_count_pending_row = shell->table_count_row;
        shell->table_count_pending_col = shell->table_count_col;
        shell->table_count_dialog_open = false;
    }
    cui_dialog_end(ctx);
}

/* Upload command confirmation (NFR-SEC-003): shows the complete command line
 * the first time an upload would run. Upload accepts, Cancel closes; the app
 * drains upload_confirm_result after the frame. */
static void build_upload_confirm_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts cb;

    if (!shell->upload_confirm_open) return;
    memset(&opts, 0, sizeof opts);
    opts.width = 640;
    opts.no_close_button = true;
    opts.description = shell->upload_confirm_text;
    if (!cui_dialog_begin(ctx, YAMD_T("Run Upload Command"), &shell->upload_confirm_open, &opts)) return;
    if (!shell->upload_confirm_open) {
        shell->upload_confirm_result = -1;
        cui_dialog_end(ctx);
        return;
    }
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE)) shell->upload_confirm_open = false;
    if (!shell->upload_confirm_open) {
        shell->upload_confirm_result = -1;
        cui_dialog_end(ctx);
        return;
    }
    cui_dialog_footer_begin(ctx);
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("Cancel"), &cb)) {
        shell->upload_confirm_result = -1;
        shell->upload_confirm_open = false;
    }
    cb.variant = CUI_BUTTON_PRIMARY;
    if (cui_button_ex(ctx, YAMD_T("Upload"), &cb)) {
        shell->upload_confirm_result = 1;
        shell->upload_confirm_open = false;
    }
    cui_dialog_footer_end(ctx);
    cui_dialog_end(ctx);
}

/* Ctrl+Click confirmation (FR-MD-007): external URLs and linked files that do
 * not exist yet wait here. The request is handed to the app only after the
 * user accepts; Cancel/Esc leaves the document and browser untouched. */
static void build_link_confirm_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts cb;
    int create;

    if (!shell->link_confirm_open) return;
    create = shell->link_confirm_kind == 2;
    memset(&opts, 0, sizeof opts);
    opts.width = 640;
    opts.no_close_button = true;
    if (!cui_dialog_begin(ctx,
                          create ? YAMD_T("Create linked file?") : YAMD_T("Open external link?"),
                          &shell->link_confirm_open, &opts))
        return;
    if (!shell->link_confirm_open) {
        cui_dialog_end(ctx);
        return;
    }
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE)) {
        shell->link_confirm_open = false;
        cui_dialog_end(ctx);
        return;
    }
    if (create) {
        cui_text_ex(ctx, YAMD_T("The linked file does not exist. Create it?"), NULL);
        if (shell->link_confirm_path[0]) cui_muted(ctx, shell->link_confirm_path);
    } else {
        cui_text_ex(ctx, YAMD_T("Open this address in your browser?"), NULL);
        if (shell->link_confirm_url[0]) cui_muted(ctx, shell->link_confirm_url);
    }
    cui_dialog_footer_begin(ctx);
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("Cancel"), &cb)) shell->link_confirm_open = false;
    cb.variant = CUI_BUTTON_PRIMARY;
    if (cui_button_ex(ctx, create ? YAMD_T("Create") : YAMD_T("Open"), &cb)) {
        if (create) {
            snprintf(shell->link_create_path, sizeof shell->link_create_path, "%s",
                     shell->link_confirm_path);
            shell->link_create_pending = 1;
        } else {
            snprintf(shell->link_open_target, sizeof shell->link_open_target, "%s",
                     shell->link_confirm_url);
            shell->link_open_pending = 1;
        }
        shell->link_confirm_open = false;
    }
    cui_dialog_footer_end(ctx);
    cui_dialog_end(ctx);
}

/* External command confirmation (FR-IO-007, NFR-SEC-003): shows the complete
 * formatted command line before the first run of a configured external
 * command. Run accepts, Cancel closes; the app drains external_confirm_result
 * after the frame. */
static void build_external_confirm_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts cb;

    if (!shell->external_confirm_open) return;
    memset(&opts, 0, sizeof opts);
    opts.width = 640;
    opts.no_close_button = true;
    opts.description = shell->external_confirm_text;
    if (!cui_dialog_begin(ctx, YAMD_T("Run External Command"), &shell->external_confirm_open, &opts))
        return;
    if (!shell->external_confirm_open) {
        shell->external_confirm_result = -1;
        cui_dialog_end(ctx);
        return;
    }
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE)) shell->external_confirm_open = false;
    if (!shell->external_confirm_open) {
        shell->external_confirm_result = -1;
        cui_dialog_end(ctx);
        return;
    }
    cui_dialog_footer_begin(ctx);
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("Cancel"), &cb)) {
        shell->external_confirm_result = -1;
        shell->external_confirm_open = false;
    }
    cb.variant = CUI_BUTTON_PRIMARY;
    if (cui_button_ex(ctx, YAMD_T("Run"), &cb)) {
        shell->external_confirm_result = 1;
        shell->external_confirm_open = false;
    }
    cui_dialog_footer_end(ctx);
    cui_dialog_end(ctx);
}

/* Image Operations panel (FR-IMG-006/007/008, docs/03 §3.7): the panel
 * collects every image action in one modal: insert a local picture, the save
 * rule used when inserting, the document's root path, uploading all local
 * images, and moving or copying all referenced images into a folder. Actions
 * hand their request and field values to the app after the frame; the save
 * rule select takes effect immediately without closing the panel. Buttons
 * that edit the document are disabled in read-only mode. */
static void build_image_ops_dialog(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc) {
    const char *rules[3] = {
        YAMD_T("Keep original location"), YAMD_T("Copy to folder"), YAMD_T("Upload with command")
    };
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_select_opts so;
    cui_input_opts io;
    cui_button_opts cb;
    int flags, readonly = yamd_doc_readonly(doc);

    memset(&opts, 0, sizeof opts);
    opts.width = 560;
    opts.no_close_button = true;
    if (!cui_dialog_begin(ctx, YAMD_T("Image Operations"), &shell->image_ops_open, &opts)) return;
    if (!shell->image_ops_open) {
        cui_dialog_end(ctx);
        return;
    }
    cui_push_id(ctx, "image-ops");
    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    cb.disabled = readonly != 0;
    if (cui_button_ex(ctx, YAMD_T("Insert local image..."), &cb)) {
        shell->image_op_pending = 1;
        shell->image_op = YAMD_IMAGE_OP_INSERT;
        shell->image_ops_open = false;
    }
    memset(&so, 0, sizeof so);
    so.label = YAMD_T("When inserting a local image");
    so.width = CUI_FILL;
    if (cui_select_ex(ctx, "rule", rules, 3, &shell->image_ops_rule, &so)) {
        shell->image_op_pending = 1;
        shell->image_op = YAMD_IMAGE_OP_SET_RULE;
        shell->image_op_rule = shell->image_ops_rule;
    }
    memset(&io, 0, sizeof io);
    io.label = YAMD_T("Image root path (typora-root-url)");
    io.placeholder = "./assets";
    io.hint = YAMD_T("Relative image paths in this document resolve from here. Clear to remove.");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    flags = cui_input_ex(ctx, "root", shell->image_ops_root, sizeof shell->image_ops_root, &io);
    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    cb.disabled = readonly != 0;
    if (cui_button_ex(ctx, YAMD_T("Set root path"), &cb) || ((flags & CUI_SUBMITTED) && !readonly)) {
        shell->image_op_pending = 1;
        shell->image_op = YAMD_IMAGE_OP_SET_ROOT;
        snprintf(shell->image_op_root, sizeof shell->image_op_root, "%s",
                 shell->image_ops_root);
        shell->image_ops_open = false;
    }
    memset(&io, 0, sizeof io);
    io.label = YAMD_T("Folder for all images");
    io.placeholder = "assets";
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    (void)cui_input_ex(ctx, "folder", shell->image_ops_folder, sizeof shell->image_ops_folder,
                       &io);
    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    if (cui_button_ex(ctx, YAMD_T("Browse..."), &cb)) {
        shell->image_ops_folder_picker_open = true;
        snprintf(shell->image_ops_folder_start, sizeof shell->image_ops_folder_start, "%s",
                 shell->image_ops_folder[0] ? shell->image_ops_folder : "");
    }
    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    cb.disabled = readonly != 0;
    if (cui_button_ex(ctx, YAMD_T("Upload all images"), &cb)) {
        shell->image_op_pending = 1;
        shell->image_op = YAMD_IMAGE_OP_UPLOAD_ALL;
        shell->image_ops_open = false;
    }
    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    if (cui_button_ex(ctx, YAMD_T("Upload settings..."), &cb)) {
        shell->image_op_pending = 1;
        shell->image_op = YAMD_IMAGE_OP_OPEN_UPLOAD_SETTINGS;
        shell->image_ops_open = false;
    }
    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    cb.disabled = readonly != 0;
    if (cui_button_ex(ctx, YAMD_T("Copy all images"), &cb)) {
        shell->image_op_pending = 1;
        shell->image_op = YAMD_IMAGE_OP_COPY_ALL;
        snprintf(shell->image_op_folder, sizeof shell->image_op_folder, "%s",
                 shell->image_ops_folder);
        shell->image_ops_open = false;
    }
    if (cui_button_ex(ctx, YAMD_T("Move all images"), &cb)) {
        shell->image_op_pending = 1;
        shell->image_op = YAMD_IMAGE_OP_MOVE_ALL;
        snprintf(shell->image_op_folder, sizeof shell->image_op_folder, "%s",
                 shell->image_ops_folder);
        shell->image_ops_open = false;
    }
    cui_dialog_footer_begin(ctx);
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("Close"), &cb)) shell->image_ops_open = false;
    cui_dialog_footer_end(ctx);
    cui_pop_id(ctx);
    cui_dialog_end(ctx);
}

static void shell_capture_upload_settings(yamd_shell *shell, yamd_image_op op) {
    shell->image_op_pending = 1;
    shell->image_op = op;
    shell->image_op_preset = shell->upload_settings_preset;
    snprintf(shell->image_op_command, sizeof shell->image_op_command, "%s",
             shell->upload_settings_command);
}

/* Upload tool settings (FR-IMG-008, docs/03 §3.9.13): pick a tool preset
 * (selecting one fills its default command line; Custom keeps what was
 * typed), edit the command, then Save or Test upload. The protocol is always
 * "command + image path as the last argument, URL on the first output line",
 * and the hint shows the current preset's example. */
static void build_upload_settings_dialog(yamd_shell *shell, yamd_ui *ui) {
    const char *items[YAMD_UPLOAD_PRESET_COUNT];
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_select_opts so;
    cui_input_opts io;
    cui_button_opts cb;
    char hint[320];
    int i, changed;

    if (!shell->upload_settings_open) return;
    memset(&opts, 0, sizeof opts);
    opts.width = 620;
    opts.no_close_button = true;
    if (!cui_dialog_begin(ctx, YAMD_T("Upload Settings"), &shell->upload_settings_open, &opts)) return;
    if (!shell->upload_settings_open) {
        cui_dialog_end(ctx);
        return;
    }
    if (shell->upload_settings_preset < 0 ||
        shell->upload_settings_preset >= YAMD_UPLOAD_PRESET_COUNT)
        shell->upload_settings_preset = YAMD_UPLOAD_PRESET_CUSTOM;
    for (i = 0; i < YAMD_UPLOAD_PRESET_COUNT; i++)
        items[i] = YAMD_T(yamd_upload_preset_label(i));

    cui_push_id(ctx, "upload-settings");
    memset(&so, 0, sizeof so);
    so.label = YAMD_T("Upload tool");
    so.width = CUI_FILL;
    changed = cui_select_ex(ctx, "preset", items, YAMD_UPLOAD_PRESET_COUNT,
                            &shell->upload_settings_preset, &so);
    if (changed && shell->upload_settings_preset != YAMD_UPLOAD_PRESET_CUSTOM)
        snprintf(shell->upload_settings_command, sizeof shell->upload_settings_command, "%s",
                 yamd_upload_preset_command(shell->upload_settings_preset));

    if (shell->upload_settings_preset == YAMD_UPLOAD_PRESET_CUSTOM)
        snprintf(hint, sizeof hint, "%s",
                 YAMD_T("Image path is the last argument; example: my-uploader upload"));
    else if (shell->upload_settings_preset == YAMD_UPLOAD_PRESET_IPIC)
        snprintf(hint, sizeof hint, "%s",
                 YAMD_T("macOS only: opens iPic via iPic:///upload; the address returns on a "
                        "localhost callback."));
    else
        snprintf(hint, sizeof hint,
                 YAMD_T("Image path is the last argument; example: %s <image path>"),
                 yamd_upload_preset_command(shell->upload_settings_preset));
    memset(&io, 0, sizeof io);
    io.label = YAMD_T("Upload command");
    io.placeholder = shell->upload_settings_preset == YAMD_UPLOAD_PRESET_IPIC
                         ? YAMD_T("Built-in iPic URL scheme")
                         : "picgo upload";
    io.hint = hint;
    io.width = CUI_FILL;
    io.disabled = shell->upload_settings_preset == YAMD_UPLOAD_PRESET_IPIC;
    (void)cui_input_ex(ctx, "command", shell->upload_settings_command,
                       sizeof shell->upload_settings_command, &io);

    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    if (cui_button_ex(ctx, YAMD_T("Test upload"), &cb)) {
        shell_capture_upload_settings(shell, YAMD_IMAGE_OP_TEST_UPLOAD);
        shell->upload_settings_open = false;
    }
    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    if (cui_button_ex(ctx, YAMD_T("Save"), &cb)) {
        shell_capture_upload_settings(shell, YAMD_IMAGE_OP_SAVE_UPLOAD);
        shell->upload_settings_open = false;
    }
    cui_dialog_footer_begin(ctx);
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("Close"), &cb)) shell->upload_settings_open = false;
    cui_dialog_footer_end(ctx);
    cui_pop_id(ctx);
    cui_dialog_end(ctx);
}

/* Export dialog (FR-IO-002/008, docs/03 §3.9.11): the formats on the left,
 * the selected format's options on the right. All nine formats are
 * implemented, each with its own note/options; out-of-range formats keep the
 * Export button disabled. "Export with last settings" ignores the working
 * selections and asks the app to reuse the last successful export. */
static void build_export_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_box row, left, right;
    cui_button_opts cb;
    cui_input_opts io;
    cui_scroll_opts sc;
    bool b;
    int format, i, available;

    if (!shell->export_dialog_open) {
        if (shell->export_visible && !shell->export_request_pending && !shell->export_pending &&
            !shell->export_picker_open)
            shell->export_visible = 0;
        return;
    }
    format = shell->export_work.format;
    if (format < 0 || format >= YAMD_EXPORT_FORMAT_COUNT) format = YAMD_EXPORT_HTML;
    shell->export_work.format = format;
    available = yamd_export_format_available(format);
    memset(&opts, 0, sizeof opts);
    opts.width = 640;
    opts.no_close_button = true;
    if (!cui_dialog_begin(ctx, YAMD_T("Export"), &shell->export_dialog_open, &opts)) return;
    if (!shell->export_dialog_open) {
        if (!shell->export_request_pending && !shell->export_pending && !shell->export_picker_open)
            shell->export_visible = 0;
        cui_dialog_end(ctx);
        return;
    }
    cui_push_id(ctx, "export");
    memset(&row, 0, sizeof row);
    row.id = "export-layout";
    row.dir = CUI_ROW;
    row.width = CUI_FILL;
    row.gap = 16;
    row.align = CUI_ALIGN_START;
    cui_box_begin(ctx, &row);
    memset(&left, 0, sizeof left);
    left.id = "export-formats";
    left.dir = CUI_COLUMN;
    left.width = CUI_PX(170);
    left.gap = 4;
    cui_box_begin(ctx, &left);
    cui_muted(ctx, YAMD_T("Format"));
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        int fi = shell->export_menu.order[i];
        if (fi < 0 || fi >= YAMD_EXPORT_FORMAT_COUNT ||
            !yamd_export_menu_is_shown(&shell->export_menu, fi))
            continue;
        memset(&cb, 0, sizeof cb);
        cb.size = CUI_SIZE_SM;
        cb.width = CUI_FILL;
        cb.selected = fi == format;
        if (cui_button_ex(ctx, export_menu_display_label(shell, fi), &cb))
            shell->export_work.format = fi;
    }
    /* A format click in the loop takes effect in the same frame for the
     * options pane and the Export button. */
    format = shell->export_work.format;
    if (format < 0 || format >= YAMD_EXPORT_FORMAT_COUNT) format = YAMD_EXPORT_HTML;
    available = yamd_export_format_available(format);
    cui_box_end(ctx);
    /* The options pane scrolls inside a body capped to the window height: the
     * PDF options are taller than the default 1080x720 window and would push
     * the footer (Close / Export) below the bottom edge. The budget matches the
     * Preferences dialog: 48 panel padding + 24 header + 32 two gaps + 44
     * footer = 148. */
    {
        double max_body = (double)cui_viewport_size(ctx).y - 48.0 - 148.0;
        if (max_body < 120.0) max_body = 120.0;
        if (shell->export_body_format != format) {
            shell->export_body_format = format;
            cui_scroll_to(ctx, "export-options-scroll", 0.0f);
        }
        memset(&sc, 0, sizeof sc);
        sc.id = "export-options-scroll";
        sc.width = CUI_FILL;
        sc.height = CUI_PX((float)max_body);
        sc.fade_edges = true;
        sc.always_bar = true;
        cui_scroll_begin(ctx, &sc);
    }
    memset(&right, 0, sizeof right);
    right.id = "export-options";
    right.dir = CUI_COLUMN;
    right.width = CUI_FILL;
    right.gap = 8;
    right.pad_right = 10.0f; /* leave the scrollbar its own gutter */
    cui_box_begin(ctx, &right);
    if (shell->export_visible)
        cui_muted(ctx, YAMD_T("Visible range only: the export covers the blocks currently on screen."));
    if (format == YAMD_EXPORT_HTML) {
        b = shell->export_work.include_theme != 0;
        if (cui_switch_ex(ctx, YAMD_T("Include theme styles"), &b, NULL))
            shell->export_work.include_theme = b ? 1 : 0;
        b = shell->export_work.outline != 0;
        if (cui_switch_ex(ctx, YAMD_T("Outline sidebar"), &b, NULL))
            shell->export_work.outline = b ? 1 : 0;
        b = shell->export_work.embed_images != 0;
        if (cui_switch_ex(ctx, YAMD_T("Embed local images"), &b, NULL))
            shell->export_work.embed_images = b ? 1 : 0;
        b = shell->export_work.strict != 0;
        if (cui_switch_ex(ctx, YAMD_T("Strict GFM"), &b, NULL))
            shell->export_work.strict = b ? 1 : 0;
        cui_muted(ctx,
                  YAMD_T("Theme styles embed the active theme's CSS files. Embedded images become "
                  "data URIs and keep their relative URL when missing."));
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Theme");
        io.placeholder = YAMD_T("Current theme");
        io.hint = YAMD_T("Theme name from the themes folder for this export; empty uses the active theme.");
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-theme", shell->export_work.theme,
                           sizeof shell->export_work.theme, &io);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Extra <head> content");
        io.placeholder = "<meta name=\"author\" content=\"...\">";
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        io.height = 56.0f;
        (void)cui_textarea_ex(ctx, "export-head-extra", shell->export_work.head_extra,
                              sizeof shell->export_work.head_extra, &io);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Extra <body> content");
        io.placeholder = "<footer>...</footer>";
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        io.height = 56.0f;
        (void)cui_textarea_ex(ctx, "export-body-extra", shell->export_work.body_extra,
                              sizeof shell->export_work.body_extra, &io);
    } else if (format == YAMD_EXPORT_PDF) {
        b = shell->export_work.pdf_page_break_h1 != 0;
        if (cui_switch_ex(ctx, YAMD_T("Page break before H1"), &b, NULL))
            shell->export_work.pdf_page_break_h1 = b ? 1 : 0;
        b = shell->export_work.pdf_bookmarks != 0;
        if (cui_switch_ex(ctx, YAMD_T("Bookmarks"), &b, NULL))
            shell->export_work.pdf_bookmarks = b ? 1 : 0;
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Paper");
        io.placeholder = YAMD_T("a4, letter, legal, a3, a5 or WxH");
        io.hint = YAMD_T("Paper name, or a custom width x height in points.");
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-pdf-paper", shell->export_work.pdf_paper,
                           sizeof shell->export_work.pdf_paper, &io);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Margins (pt)");
        io.placeholder = YAMD_T("57 or top,right,bottom,left");
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-pdf-margins", shell->export_work.pdf_margins,
                           sizeof shell->export_work.pdf_margins, &io);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Header");
        io.placeholder = "{title} - {page} / {pages}";
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-pdf-header", shell->export_work.pdf_header,
                           sizeof shell->export_work.pdf_header, &io);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Footer");
        io.placeholder = YAMD_T("{page} of {pages}");
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-pdf-footer", shell->export_work.pdf_footer,
                           sizeof shell->export_work.pdf_footer, &io);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Title");
        io.placeholder = YAMD_T("Document");
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-pdf-title", shell->export_work.pdf_title,
                           sizeof shell->export_work.pdf_title, &io);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Author");
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-pdf-author", shell->export_work.pdf_author,
                           sizeof shell->export_work.pdf_author, &io);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Subject");
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-pdf-subject", shell->export_work.pdf_subject,
                           sizeof shell->export_work.pdf_subject, &io);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Keywords");
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-pdf-keywords", shell->export_work.pdf_keywords,
                           sizeof shell->export_work.pdf_keywords, &io);
        cui_muted(ctx,
                  YAMD_T("Header and footer variables: {title}, {page}, {pages}. Bookmarks follow the "
                  "headings; the PDF embeds the active font and real text."));
    } else if (format == YAMD_EXPORT_IMAGE) {
        static const char *const k_image_formats[] = { "PNG", "JPEG" };
        cui_select_opts so;
        cui_number_opts no;
        double v;
        if (shell->export_work.image_format != YAMD_IMAGE_FORMAT_JPEG)
            shell->export_work.image_format = YAMD_IMAGE_FORMAT_PNG;
        memset(&so, 0, sizeof so);
        so.label = YAMD_T("Format");
        so.width = CUI_FILL;
        (void)cui_select_ex(ctx, "export-image-format", k_image_formats, 2,
                            &shell->export_work.image_format, &so);
        memset(&no, 0, sizeof no);
        no.label = YAMD_T("Width");
        no.step = 10.0;
        no.decimals = 0;
        no.suffix = "px";
        no.width = CUI_FILL;
        v = (double)shell->export_work.image_width;
        if (cui_number_ex(ctx, "export-image-width", &v, (double)YAMD_IMAGE_EXPORT_WIDTH_MIN,
                          (double)YAMD_IMAGE_EXPORT_WIDTH_MAX, &no))
            shell->export_work.image_width = (int)(v + 0.5);
        memset(&no, 0, sizeof no);
        no.label = YAMD_T("Font size");
        no.step = 1.0;
        no.decimals = 0;
        no.suffix = "pt";
        no.width = CUI_FILL;
        v = (double)shell->export_work.image_font_size;
        if (cui_number_ex(ctx, "export-image-font-size", &v, (double)YAMD_IMAGE_EXPORT_FONT_MIN,
                          (double)YAMD_IMAGE_EXPORT_FONT_MAX, &no))
            shell->export_work.image_font_size = (int)(v + 0.5);
        memset(&no, 0, sizeof no);
        no.label = YAMD_T("Quality");
        no.step = 5.0;
        no.decimals = 0;
        no.width = CUI_FILL;
        v = (double)shell->export_work.image_quality;
        if (cui_number_ex(ctx, "export-image-quality", &v,
                          (double)YAMD_IMAGE_EXPORT_QUALITY_MIN,
                          (double)YAMD_IMAGE_EXPORT_QUALITY_MAX, &no))
            shell->export_work.image_quality = (int)(v + 0.5);
        memset(&io, 0, sizeof io);
        io.label = YAMD_T("Theme");
        io.placeholder = YAMD_T("Current theme");
        io.hint = YAMD_T("Theme name from the themes folder for this export; empty uses the active theme.");
        io.size = CUI_SIZE_SM;
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, "export-theme", shell->export_work.theme,
                           sizeof shell->export_work.theme, &io);
        cui_muted(ctx,
                  YAMD_T("The image is width pixels wide with a 24 px margin. PNG quality 1-100 selects "
                  "compression effort and stays lossless; JPEG quality 1-100 is lossy."));
    } else if (format == YAMD_EXPORT_LATEX) {
        cui_muted(ctx,
                  YAMD_T("LaTeX export writes a standalone .tex document with headings, lists, tables, "
                  "code blocks, math, links, images and footnotes."));
    } else if (format == YAMD_EXPORT_RTF) {
        cui_muted(ctx,
                  YAMD_T("RTF export writes a formatted document with headings, lists, tables, code "
                  "blocks, links, images, math and footnotes."));
    } else if (format == YAMD_EXPORT_MEDIAWIKI) {
        cui_muted(ctx,
                  YAMD_T("MediaWiki export writes wiki markup with headings, lists, tables, code blocks, "
                  "links, images, math and footnotes."));
    } else if (format == YAMD_EXPORT_DOCX) {
        cui_muted(ctx,
                  YAMD_T("Word (DOCX) export writes a WordprocessingML package with styles, numbering, "
                  "footnotes, tables, links, images and math."));
    } else if (format == YAMD_EXPORT_ODT) {
        cui_muted(ctx,
                  YAMD_T("OpenDocument (ODT) export writes an ODF text package with styles, lists, "
                  "tables, links, images, math and footnotes."));
    } else if (format == YAMD_EXPORT_EPUB) {
        cui_muted(ctx,
                  YAMD_T("ePub export writes an EPUB 3 package with chapters split at level-1 headings, "
                  "a navigation document, NCX, styles, links, images and footnotes."));
    } else {
        char note[160];
        snprintf(note, sizeof note,
                 YAMD_T("%s export is not available yet. Choose HTML to export in this build."),
                 YAMD_T(yamd_export_format_label(format)));
        cui_muted(ctx, note);
    }
    cui_box_end(ctx);
    cui_scroll_end(ctx);
    cui_box_end(ctx);
    cui_dialog_footer_begin(ctx);
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("Close"), &cb)) {
        shell->export_dialog_open = false;
        shell->export_visible = 0;
    }
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("External command"), &cb)) {
        shell->export_request_pending = 3;
        shell->export_dialog_open = false;
    }
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("Export with last settings"), &cb)) {
        shell->export_request_pending = 2;
        shell->export_dialog_open = false;
    }
    memset(&cb, 0, sizeof cb);
    cb.variant = CUI_BUTTON_PRIMARY;
    cb.disabled = !available;
    if (cui_button_ex(ctx, YAMD_T("Export"), &cb)) {
        shell->export_request_pending = 1;
        shell->export_dialog_open = false;
    }
    cui_dialog_footer_end(ctx);
    cui_pop_id(ctx);
    cui_dialog_end(ctx);
}

/* ---- Preferences pages (FR-PREF-001, docs/04 §4.11.2) ------------------- */

static void pref_page_general(yamd_shell *shell, cui_ctx *ctx) {
    const char *items[YAMD_I18N_MAX_LANGUAGES];
    cui_select_opts so;
    int count = yamd_i18n_language_count(), i, idx = 0;
    if (count > YAMD_I18N_MAX_LANGUAGES) count = YAMD_I18N_MAX_LANGUAGES;
    if (count < 0) count = 0;
    for (i = 0; i < count; i++) items[i] = yamd_i18n_language_name(i);
    for (i = 0; i < count; i++) {
        const char *id = yamd_i18n_language_id(i);
        if (id && strcmp(id, shell->preferences_language) == 0) {
            idx = i;
            break;
        }
    }
    memset(&so, 0, sizeof so);
    so.label = YAMD_T("Language");
    so.width = CUI_FILL;
    if (count > 0 && cui_select_ex(ctx, "language", items, count, &idx, &so)) {
        const char *id = yamd_i18n_language_id(idx);
        if (id) snprintf(shell->preferences_language, sizeof shell->preferences_language, "%s", id);
    }
    cui_muted(ctx,
              YAMD_T("Changes the interface language immediately after saving. Document content is "
              "not affected."));
    (void)cui_switch_ex(ctx, YAMD_T("Restore previous session"), &shell->preferences_restore_session, NULL);
    cui_muted(ctx, YAMD_T("Reopen the tabs from the last session when YaMD starts without a file."));
    (void)cui_switch_ex(ctx, YAMD_T("Check for updates automatically"), &shell->preferences_auto_update,
                        NULL);
    cui_muted(ctx,
              YAMD_T("Check for a newer version when YaMD starts. Nothing is downloaded or "
              "installed without asking."));
}

/* One selector per theme mode: the six built-in presets plus a custom entry.
 * The custom filename input only expands under the dropdown when a non-preset
 * name is active or the user picks the custom item, so the UI never shows two
 * controls repeating the same theme name side by side. */
static void pref_theme_selector(yamd_shell *shell, cui_ctx *ctx, int dark) {
    static const char *const k_presets[] = {
        "github", "newsprint", "night", "pixyll", "whitey", "gothic"
    };
    const char *cur = dark ? shell->preferences_dark_theme : shell->preferences_light_theme;
    const char *items[7];
    char *buf = dark ? shell->preferences_dark_theme : shell->preferences_light_theme;
    cui_input_opts io;
    cui_select_opts so;
    int sel = 6, p;
    bool custom_ui;
    for (p = 0; p < 6; p++) {
        items[p] = k_presets[p];
        if (strcmp(cur, k_presets[p]) == 0) sel = p;
    }
    items[6] = YAMD_T("Custom CSS file name...");
    custom_ui = shell->preferences_theme_custom_ui[dark];
    if (custom_ui) sel = 6;
    memset(&so, 0, sizeof so);
    so.width = CUI_FILL;
    so.label = YAMD_T(dark ? "Dark theme" : "Light theme");
    so.searchable = true;
    if (cui_select_ex(ctx, dark ? "dark-theme" : "light-theme", items, 7, &sel, &so)) {
        if (sel >= 0 && sel < 6) {
            snprintf(buf, sizeof shell->preferences_light_theme, "%s", k_presets[sel]);
            custom_ui = false;
        } else if (sel == 6) {
            custom_ui = true;
        }
        shell->preferences_theme_custom_ui[dark] = custom_ui;
    }
    if (sel == 6) {
        memset(&io, 0, sizeof io);
        io.placeholder = dark ? "night" : "github";
        io.width = CUI_FILL;
        (void)cui_input_ex(ctx, dark ? "dark-theme-custom" : "light-theme-custom",
                           buf, sizeof shell->preferences_light_theme, &io);
    }
}

static void pref_page_appearance(yamd_shell *shell, cui_ctx *ctx) {
    const char *font_items[YAMD_FONT_CHOICE_MAX];
    int font_map[YAMD_FONT_CHOICE_MAX];
    int font_n = 0, font_sel = 0, font_cur, i;
    cui_box row;
    cui_select_opts so;
    cui_number_opts no;
    (void)cui_switch_ex(ctx, YAMD_T("Dark mode"), &shell->preferences_dark, NULL);
    pref_theme_selector(shell, ctx, 0);
    pref_theme_selector(shell, ctx, 1);
    cui_muted(ctx,
              YAMD_T("Theme names are CSS file stems in themes/; same-named CSS files override presets."));
    font_items[font_n] = YAMD_T("System default");
    font_map[font_n++] = 0;
    for (i = 1; i < yamd_font_choice_count() && font_n < YAMD_FONT_CHOICE_MAX; i++) {
        if (!yamd_font_choice_available(i)) continue;
        font_items[font_n] = yamd_font_choice_label(i);
        font_map[font_n++] = i;
    }
    font_cur = yamd_font_choice_index(shell->preferences_font_family);
    if (font_cur < 0) {
        font_cur = 0;
        shell->preferences_font_family[0] = '\0';
    }
    for (i = 0; i < font_n; i++)
        if (font_map[i] == font_cur) {
            font_sel = i;
            break;
        }
    memset(&row, 0, sizeof row);
    row.dir = CUI_ROW;
    row.width = CUI_FILL;
    row.gap = 12.0f;
    row.align = CUI_ALIGN_START;
    cui_box_begin(ctx, &row);
    memset(&so, 0, sizeof so);
    so.label = YAMD_T("Body font");
    so.width = CUI_FILL;
    so.searchable = true;
    if (cui_select_ex(ctx, "font-family", font_items, font_n, &font_sel, &so) &&
        font_sel >= 0 && font_sel < font_n) {
        snprintf(shell->preferences_font_family, sizeof shell->preferences_font_family, "%s",
                 yamd_font_choice_id(font_map[font_sel]));
    }
    memset(&no, 0, sizeof no);
    no.label = YAMD_T("Body font size");
    no.step = 1.0;
    no.decimals = 0;
    no.suffix = "pt";
    no.width = CUI_PX(170.0f);
    (void)cui_number_ex(ctx, "font-size", &shell->preferences_font_size,
                        (double)YAMD_FONT_SIZE_MIN, (double)YAMD_FONT_SIZE_MAX, &no);
    {
        cui_number_opts wo;
        memset(&wo, 0, sizeof wo);
        wo.label = YAMD_T("Content width");
        wo.step = 20.0;
        wo.decimals = 0;
        wo.suffix = "pt";
        wo.width = CUI_PX(170.0f);
        (void)cui_number_ex(ctx, "content-width", &shell->preferences_content_width,
                            (double)YAMD_CONTENT_WIDTH_MIN, (double)YAMD_CONTENT_WIDTH_MAX,
                            &wo);
    }
    cui_box_end(ctx);
    cui_muted(ctx,
              YAMD_T("Typeface for document text. System default follows the platform UI font."));
    (void)cui_switch_ex(ctx, YAMD_T("Show status bar"), &shell->preferences_show_status_bar, NULL);
}

static void pref_page_editor(yamd_shell *shell, cui_ctx *ctx) {
    static const char *const k_eols[] = { "LF", "CRLF", "CR" };
    cui_select_opts so;
    memset(&so, 0, sizeof so);
    so.label = YAMD_T("Default line ending");
    so.width = CUI_FILL;
    (void)cui_select_ex(ctx, "default-eol", k_eols, 3, &shell->preferences_default_eol, &so);
    cui_muted(ctx,
              YAMD_T("Used for new documents; files that already exist keep their own line endings."));
    (void)cui_switch_ex(ctx, YAMD_T("Auto pair brackets"), &shell->preferences_auto_pair_brackets, NULL);
    (void)cui_switch_ex(ctx, YAMD_T("Auto pair markdown"), &shell->preferences_auto_pair_markdown, NULL);
    cui_muted(ctx,
              YAMD_T("Brackets pairs ()[]{} and quotes; Markdown mode pairs * ~ ` _ and wraps "
              "selections with = $ ^."));
    (void)cui_switch_ex(ctx, YAMD_T("Smart quotes"), &shell->preferences_smart_quotes, NULL);
    (void)cui_switch_ex(ctx, YAMD_T("Smart dashes"), &shell->preferences_smart_dashes, NULL);
    cui_muted(ctx,
              YAMD_T("Typed straight quotes become curly quotes; -- becomes an en dash, --- an em dash "
              "and ... an ellipsis. Skipped in code and math."));
}

static void pref_page_markdown(yamd_shell *shell, cui_ctx *ctx) {
    cui_input_opts io;
    (void)cui_switch_ex(ctx, YAMD_T("Highlight code blocks"), &shell->preferences_code_highlight, NULL);
    cui_muted(ctx, YAMD_T("Colour fenced code blocks whose language is known."));
    (void)cui_switch_ex(ctx, YAMD_T("Code line numbers"), &shell->preferences_code_line_numbers, NULL);
    (void)cui_switch_ex(ctx, YAMD_T("Wrap code blocks"), &shell->preferences_code_wrap, NULL);
    cui_muted(ctx, YAMD_T("Wrap long code lines at the column edge instead of scrolling sideways."));
    memset(&io, 0, sizeof io);
    io.label = YAMD_T("Default code language");
    io.placeholder = YAMD_T("e.g. python");
    io.hint = YAMD_T("Language for new code blocks (Ctrl+Shift+K); empty uses the last language chosen.");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    (void)cui_input_ex(ctx, "code-default-language", shell->preferences_code_default_language,
                       sizeof shell->preferences_code_default_language, &io);
    (void)cui_switch_ex(ctx, YAMD_T("Strict mode"), &shell->preferences_markdown_strict, NULL);
    cui_muted(ctx,
              YAMD_T("GFM only: disables front matter, math, diagrams, footnotes, emoji, highlight, "
              "sub/superscript and admonitions."));
}

static void pref_page_files(yamd_shell *shell, cui_ctx *ctx) {
    cui_number_opts no;
    memset(&no, 0, sizeof no);
    no.label = YAMD_T("Autosave interval");
    no.step = 5.0;
    no.decimals = 0;
    no.suffix = "s";
    no.width = CUI_FILL;
    (void)cui_number_ex(ctx, "autosave-interval", &shell->preferences_autosave_interval, 0.0,
                        (double)YAMD_AUTOSAVE_MAX, &no);
    cui_muted(ctx,
              YAMD_T("Seconds between timed saves of modified files; 0 turns timed autosave off. "
              "Recovery snapshots stay on."));
}

/* Image page: insertion rule, destination folder, path style, upload tool and
 * command, with the global/document scope switch (FR-IMG-002/008). */
static void pref_page_image(yamd_shell *shell, cui_ctx *ctx, const yamd_doc *doc) {
    const char *rules[2 + 1] = {
        YAMD_T("Keep original location"), YAMD_T("Copy to folder"), YAMD_T("Upload with command")
    };
    const char *scopes[2] = { YAMD_T("Global defaults"), YAMD_T("This document") };
    const char *items[YAMD_UPLOAD_PRESET_COUNT];
    cui_select_opts so;
    cui_input_opts io;
    cui_check_opts ck;
    char hint[320];
    int i, changed, old_scope, doc_scope, ro, doc_disabled;

    for (i = 0; i < YAMD_UPLOAD_PRESET_COUNT; i++)
        items[i] = YAMD_T(yamd_upload_preset_label(i));
    if (shell->preferences_scope < 0 || shell->preferences_scope > 1)
        shell->preferences_scope = 0;
    doc_scope = shell->preferences_scope == 1;
    ro = doc && yamd_doc_readonly(doc);
    doc_disabled = doc_scope && ro;

    old_scope = shell->preferences_scope;
    memset(&so, 0, sizeof so);
    so.label = YAMD_T("Apply to");
    so.width = CUI_FILL;
    if (cui_select_ex(ctx, "scope", scopes, 2, &shell->preferences_scope, &so) &&
        shell->preferences_scope != old_scope) {
        if (old_scope == 0) {
            shell->preferences_global_rule = shell->preferences_rule;
            snprintf(shell->preferences_global_folder, sizeof shell->preferences_global_folder,
                     "%s", shell->preferences_folder);
            shell->preferences_global_relative = shell->preferences_relative;
            shell->preferences_global_dot_prefix = shell->preferences_dot_prefix;
        } else {
            shell->preferences_doc_rule = shell->preferences_rule;
            snprintf(shell->preferences_doc_folder, sizeof shell->preferences_doc_folder, "%s",
                     shell->preferences_folder);
            shell->preferences_doc_relative = shell->preferences_relative;
            shell->preferences_doc_dot_prefix = shell->preferences_dot_prefix;
        }
        if (shell->preferences_scope == 0) {
            shell->preferences_rule = shell->preferences_global_rule;
            snprintf(shell->preferences_folder, sizeof shell->preferences_folder, "%s",
                     shell->preferences_global_folder);
            shell->preferences_relative = shell->preferences_global_relative;
            shell->preferences_dot_prefix = shell->preferences_global_dot_prefix;
        } else {
            shell->preferences_rule = shell->preferences_doc_rule;
            snprintf(shell->preferences_folder, sizeof shell->preferences_folder, "%s",
                     shell->preferences_doc_folder);
            shell->preferences_relative = shell->preferences_doc_relative;
            shell->preferences_dot_prefix = shell->preferences_doc_dot_prefix;
        }
        doc_scope = shell->preferences_scope == 1;
        doc_disabled = doc_scope && ro;
    }

    memset(&ck, 0, sizeof ck);
    ck.disabled = doc_scope != 0;
    (void)cui_switch_ex(ctx, YAMD_T("Remote images"), &shell->preferences_remote_images, &ck);

    memset(&so, 0, sizeof so);
    so.label = YAMD_T("When inserting a local image");
    so.width = CUI_FILL;
    so.disabled = doc_disabled != 0;
    (void)cui_select_ex(ctx, "insert-rule", rules, 3, &shell->preferences_rule, &so);

    memset(&io, 0, sizeof io);
    io.label = doc_scope ? YAMD_T("Image folder (this document)") : YAMD_T("Image folder");
    io.placeholder = "assets";
    io.hint = YAMD_T("Default destination for copied images; empty uses <document folder>/assets.");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    io.disabled = doc_disabled != 0;
    (void)cui_input_ex(ctx, "image-folder", shell->preferences_folder,
                       sizeof shell->preferences_folder, &io);
    memset(&ck, 0, sizeof ck);
    ck.disabled = doc_disabled != 0;
    (void)cui_checkbox_ex(ctx, YAMD_T("Relative paths"), &shell->preferences_relative, &ck);
    memset(&ck, 0, sizeof ck);
    ck.disabled = doc_disabled != 0;
    (void)cui_checkbox_ex(ctx, YAMD_T("./ prefix"), &shell->preferences_dot_prefix, &ck);

    memset(&so, 0, sizeof so);
    so.label = YAMD_T("Upload tool");
    so.width = CUI_FILL;
    so.disabled = doc_scope != 0;
    changed = cui_select_ex(ctx, "upload-tool", items, YAMD_UPLOAD_PRESET_COUNT,
                            &shell->preferences_upload_preset, &so);
    if (changed && shell->preferences_upload_preset != YAMD_UPLOAD_PRESET_CUSTOM)
        snprintf(shell->preferences_upload_command, sizeof shell->preferences_upload_command,
                 "%s", yamd_upload_preset_command(shell->preferences_upload_preset));
    if (shell->preferences_upload_preset == YAMD_UPLOAD_PRESET_CUSTOM)
        snprintf(hint, sizeof hint, "%s",
                 YAMD_T("Image path is the last argument; example: my-uploader upload"));
    else if (shell->preferences_upload_preset == YAMD_UPLOAD_PRESET_IPIC)
        snprintf(hint, sizeof hint, "%s",
                 YAMD_T("macOS only: opens iPic via iPic:///upload; the address returns on a "
                        "localhost callback."));
    else
        snprintf(hint, sizeof hint,
                 YAMD_T("Image path is the last argument; example: %s <image path>"),
                 yamd_upload_preset_command(shell->preferences_upload_preset));
    memset(&io, 0, sizeof io);
    io.label = YAMD_T("Upload command");
    io.placeholder = shell->preferences_upload_preset == YAMD_UPLOAD_PRESET_IPIC
                         ? YAMD_T("Built-in iPic URL scheme")
                         : "picgo upload";
    io.hint = hint;
    io.width = CUI_FILL;
    io.disabled = doc_scope || shell->preferences_upload_preset == YAMD_UPLOAD_PRESET_IPIC;
    (void)cui_input_ex(ctx, "upload-command", shell->preferences_upload_command,
                       sizeof shell->preferences_upload_command, &io);
}

static void pref_page_export(yamd_shell *shell, cui_ctx *ctx) {
    cui_input_opts io;
    memset(&io, 0, sizeof io);
    io.label = YAMD_T("Default export folder");
    io.placeholder = YAMD_T("Beside the document");
    io.hint = YAMD_T("Export with last settings writes here directly; empty uses the document folder. "
              "~ and %VAR% are expanded.");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    (void)cui_input_ex(ctx, "export-dir", shell->preferences_export_dir,
                       sizeof shell->preferences_export_dir, &io);
    memset(&io, 0, sizeof io);
    io.label = YAMD_T("External command");
    io.placeholder = "pandoc {input} -o {output}";
    io.hint = YAMD_T("{input} is a temporary Markdown copy, {output} the chosen target and {dir} the "
              "document folder; each placeholder becomes the quoted path. The first run shows "
              "the complete command line for confirmation before anything executes.");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    (void)cui_input_ex(ctx, "export-command", shell->preferences_export_command,
                       sizeof shell->preferences_export_command, &io);
    cui_muted(ctx,
              YAMD_T("Each export's format and options are remembered after a successful export and "
              "can also be set in the document's front matter."));
    /* Custom export menu (FR-IO-010): every format stays listed so a removed
     * item can be shown again; changing a row edits the working copy only and
     * Save persists it. Shortcuts live on the Shortcuts page. */
    cui_muted(ctx,
              YAMD_T("Export menu: show, rename and reorder items; shortcuts are set on the "
              "Shortcuts page. Empty labels use the built-in name."));
    {
        cui_box menu;
        int i, move_fmt = -1, move_delta = 0;
        /* The list is laid out in full; the Preferences page body scrolls over
         * all of it (no nested scroll area with its own bar). */
        memset(&menu, 0, sizeof menu);
        menu.id = "export-menu-list";
        menu.dir = CUI_COLUMN;
        menu.width = CUI_FILL;
        menu.gap = 6;
        cui_box_begin(ctx, &menu);
        for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
            int fi = shell->preferences_export_menu.order[i];
            cui_box row;
            cui_button_opts bo;
            cui_input_opts lo;
            bool show;
            int changed;
            if (fi < 0 || fi >= YAMD_EXPORT_FORMAT_COUNT) continue;
            memset(&row, 0, sizeof row);
            row.dir = CUI_ROW;
            row.width = CUI_FILL;
            row.align = CUI_ALIGN_CENTER;
            row.gap = 6;
            cui_push_id_int(ctx, fi);
            cui_box_begin(ctx, &row);
            show = shell->preferences_export_menu.shown[fi] != 0;
            if (cui_checkbox_ex(ctx, YAMD_T("Show"), &show, NULL))
                shell->preferences_export_menu.shown[fi] = show ? 1 : 0;
            memset(&lo, 0, sizeof lo);
            lo.label = YAMD_T(yamd_export_format_label(fi));
            lo.placeholder = YAMD_T(yamd_export_format_label(fi));
            lo.size = CUI_SIZE_SM;
            lo.width = CUI_FILL;
            changed = cui_input_ex(ctx, "label", shell->preferences_export_menu.label[fi],
                                   sizeof shell->preferences_export_menu.label[fi], &lo);
            (void)changed;
            memset(&bo, 0, sizeof bo);
            bo.size = CUI_SIZE_SM;
            bo.disabled = i == 0;
            if (cui_button_ex(ctx, YAMD_T("Up"), &bo) && move_fmt < 0) {
                move_fmt = fi;
                move_delta = -1;
            }
            memset(&bo, 0, sizeof bo);
            bo.size = CUI_SIZE_SM;
            bo.disabled = i == YAMD_EXPORT_FORMAT_COUNT - 1;
            if (cui_button_ex(ctx, YAMD_T("Down"), &bo) && move_fmt < 0) {
                move_fmt = fi;
                move_delta = 1;
            }
            cui_box_end(ctx);
            cui_pop_id(ctx);
        }
        cui_box_end(ctx);
        /* Applying the move only after all rows were laid out keeps their
         * scoped ids unique within the frame; editing the order while the
         * loop reads it would draw the same row twice and could re-fire the
         * click on the duplicate. */
        if (move_fmt >= 0)
            (void)yamd_export_menu_move(&shell->preferences_export_menu, move_fmt,
                                        move_delta);
    }
}

static void pref_page_spelling(yamd_shell *shell, cui_ctx *ctx) {
    cui_input_opts io;
    cui_button_opts bo;
    (void)cui_switch_ex(ctx, YAMD_T("Enable spell checking"), &shell->preferences_spell_check,
                        NULL);
    cui_muted(ctx,
              YAMD_T("Underlines misspelled English words in prose. Code, formulas, HTML, "
                     "URLs and Chinese or Japanese text are not checked."));
    memset(&io, 0, sizeof io);
    io.label = YAMD_T("Hunspell dictionary (.dic)");
    io.placeholder = "en_US.dic";
    io.hint = YAMD_T("The matching .aff file with the same base name is loaded beside it. "
                     "Dictionaries are not bundled; point this at any Hunspell-format dictionary.");
    io.size = CUI_SIZE_SM;
    io.width = CUI_FILL;
    (void)cui_input_ex(ctx, "spell-dictionary", shell->preferences_spell_dictionary,
                       sizeof shell->preferences_spell_dictionary, &io);
    memset(&bo, 0, sizeof bo);
    bo.size = CUI_SIZE_SM;
    if (cui_button_ex(ctx, YAMD_T("Choose dictionary..."), &bo)) {
        shell->spell_picker_start[0] = '\0';
        if (shell->preferences_spell_dictionary[0])
            (void)yamd_image_path_dirname(shell->preferences_spell_dictionary,
                                          shell->spell_picker_start,
                                          sizeof shell->spell_picker_start);
        shell->spell_picker_open = true;
    }
    if (shell->preferences_spell_dictionary[0])
        cui_muted(ctx, shell->preferences_spell_dictionary);
    else
        cui_muted(ctx, YAMD_T("No dictionary selected yet."));
}

/* Shortcuts page (FR-CMD-002, docs/03 §3.8.4): every command in the table
 * with a key recorder; recording writes the working keymap directly, the
 * other commands sharing a combination are marked below the row (TC-CMD-004)
 * and Save persists and applies it. */
static void pref_page_shortcuts(yamd_shell *shell, cui_ctx *ctx) {
    cui_box list;
    size_t i;
    shell->preferences_conflicts = 0;
    /* All rows sit in the page body scroll, so the whole list and its note
     * share one scrollbar instead of a nested fixed-height area. */
    memset(&list, 0, sizeof list);
    list.id = "shortcuts-list";
    list.dir = CUI_COLUMN;
    list.width = CUI_FILL;
    list.gap = 6;
    cui_box_begin(ctx, &list);
    for (i = 0; i < yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *entry = &yamd_cmd_table[i];
        yamd_command cmd = entry->id;
        yamd_command partner;
        yamd_hotkey hk = yamd_keymap_binding(&shell->preferences_keymap, cmd);
        cui_key_combo combo;
        cui_shortcut_recorder_opts ro;
        char rid[80];
        cui_box row;
        const char *name = yamd_cmd_name(cmd);
        combo.mods = shell_cui_mods_from_hotkey(hk.mods);
        combo.key = shell_cui_key_from_hotkey(hk.key);
        if (hk.key == YAMD_HOTKEY_KEY_NONE) {
            combo.mods = 0;
            combo.key = CUI_KEY_NONE;
        }
        memset(&row, 0, sizeof row);
        row.dir = CUI_ROW;
        row.width = CUI_FILL;
        row.align = CUI_ALIGN_CENTER;
        row.gap = 8;
        cui_box_begin(ctx, &row);
        cui_label(ctx, YAMD_T(entry->label));
        cui_spacer(ctx);
        snprintf(rid, sizeof rid, "shortcut-%s", name ? name : "unknown");
        memset(&ro, 0, sizeof ro);
        ro.placeholder = YAMD_T("Click to record");
        ro.width = CUI_PX(190);
        if (cui_shortcut_recorder_ex(ctx, rid, &combo, &ro)) {
            yamd_hotkey next;
            next.mods = shell_hotkey_mods_from_cui(combo.mods);
            next.key = shell_hotkey_key_from_cui(combo.key);
            if (combo.key == CUI_KEY_NONE) {
                next.mods = 0;
                next.key = YAMD_HOTKEY_KEY_NONE;
            }
            yamd_keymap_set(&shell->preferences_keymap, cmd, next);
        }
        cui_box_end(ctx);
        partner = yamd_keymap_conflict_partner(&shell->preferences_keymap, cmd);
        if (partner != YAMD_CMD_NONE) {
            const yamd_cmd_entry *pe = yamd_cmd_find(partner);
            char note[256];
            shell->preferences_conflicts++;
            snprintf(note, sizeof note, YAMD_T("Conflicts with %s"),
                     pe && pe->label ? YAMD_T(pe->label) : YAMD_T("another command"));
            cui_muted(ctx, note);
        }
    }
    cui_box_end(ctx);
    cui_muted(ctx,
              YAMD_T("Click a shortcut and press the new combination; Backspace clears it. "
              "Save applies the bindings and writes keybindings.jsonc."));
}

/* Preferences dialog (File > Preferences..., Ctrl+,): the nine sections of
 * FR-PREF-001 in a left navigation column beside the scrolling page body.
 * The working fields are copied from yamd_settings when opened, so
 * Close/Esc discards edits; Save hands them to the app, which validates and
 * persists them in config.jsonc and applies them to the live window. */
static void build_preferences_dialog(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc) {
    const char *pages[YAMD_PREF_PAGE_COUNT] = {
        YAMD_T("General"), YAMD_T("Appearance"), YAMD_T("Editor"), YAMD_T("Markdown"),
        YAMD_T("Files"), YAMD_T("Image"), YAMD_T("Export"), YAMD_T("Spelling"),
        YAMD_T("Shortcuts")
    };
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts cb;
    int page, doc_scope, ro;

    if (!shell->preferences_open) return;
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE)) {
        shell->preferences_open = false;
        shell->preferences_refocus = 1;
        return;
    }
    memset(&opts, 0, sizeof opts);
    /* Sidebar (156pt) + gap (24pt) + a body as wide as the old tabbed panel. */
    opts.width = 860;
    opts.no_close_button = true;
    if (!cui_dialog_begin(ctx, YAMD_T("Preferences"), &shell->preferences_open, &opts)) return;
    if (!shell->preferences_open) {
        cui_dialog_end(ctx);
        return;
    }
    if (shell->preferences_rule < YAMD_IMAGE_KEEP ||
        shell->preferences_rule > YAMD_IMAGE_UPLOAD)
        shell->preferences_rule = YAMD_IMAGE_COPY;
    if (shell->preferences_upload_preset < 0 ||
        shell->preferences_upload_preset >= YAMD_UPLOAD_PRESET_COUNT)
        shell->preferences_upload_preset = YAMD_UPLOAD_PRESET_CUSTOM;
    if (shell->preferences_scope < 0 || shell->preferences_scope > 1)
        shell->preferences_scope = 0;
    if (!(shell->preferences_font_size >= (double)YAMD_FONT_SIZE_MIN &&
          shell->preferences_font_size <= (double)YAMD_FONT_SIZE_MAX))
        shell->preferences_font_size = (double)YAMD_FONT_SIZE_DEFAULT;
    if (!(shell->preferences_content_width >= (double)YAMD_CONTENT_WIDTH_MIN &&
          shell->preferences_content_width <= (double)YAMD_CONTENT_WIDTH_MAX))
        shell->preferences_content_width = (double)YAMD_CONTENT_WIDTH_DEFAULT;
    if (!(shell->preferences_autosave_interval >= 0.0 &&
          shell->preferences_autosave_interval <= (double)YAMD_AUTOSAVE_MAX))
        shell->preferences_autosave_interval = 300.0;
    if (shell->preferences_default_eol < 0 || shell->preferences_default_eol > 2)
        shell->preferences_default_eol = 0;
    doc_scope = shell->preferences_scope == 1;
    ro = doc && yamd_doc_readonly(doc);

    cui_push_id(ctx, "preferences");
    page = shell->preferences_page;
    if (page < 0 || page >= YAMD_PREF_PAGE_COUNT) page = 0;
    {
        double vh = (double)cui_viewport_size(ctx).y;
        double max_body, body_h;
        cui_scroll_opts so;
        cui_box layout, nav, body;

        /* One body height for every page, independent of the active page's
         * content: switching pages must not resize the dialog and make it
         * jump. The dialog panel never grows past the viewport (its maximum
         * height is the window height less 48pt), so the preferred body is
         * capped to that budget and the header, sidebar and footer stay
         * inside the panel; any page taller than the body scrolls inside the
         * right column. 48 panel padding + 24 header + 32 two gaps + 44
         * footer = 148. */
        max_body = vh - 48.0 - 148.0;
        if (max_body < 60.0) max_body = 60.0;
        body_h = max_body < 440.0 ? max_body : 440.0;

        memset(&layout, 0, sizeof layout);
        layout.id = "preferences-layout";
        layout.dir = CUI_ROW;
        layout.width = CUI_FILL;
        layout.gap = 24.0f;
        layout.align = CUI_ALIGN_START;
        cui_box_begin(ctx, &layout);
        memset(&nav, 0, sizeof nav);
        nav.id = "preferences-nav";
        nav.dir = CUI_COLUMN;
        nav.width = CUI_PX(156.0f);
        nav.gap = 2.0f;
        cui_box_begin(ctx, &nav);
        {
            int i;
            for (i = 0; i < YAMD_PREF_PAGE_COUNT; i++) {
                cui_nav_opts no;
                memset(&no, 0, sizeof no);
                no.selected = i == page;
                no.group = "preferences-pages";
                if (cui_nav_item_ex(ctx, pages[i], &no)) {
                    page = i;
                    shell->preferences_page = i;
                }
            }
        }
        cui_box_end(ctx);
        if (shell->preferences_body_page != page) {
            shell->preferences_body_page = page;
            cui_scroll_to(ctx, "preferences-body", 0.0f);
        }
        memset(&so, 0, sizeof so);
        so.id = "preferences-body";
        so.width = CUI_FILL;
        so.height = CUI_PX((float)body_h);
        so.fade_edges = true;
        so.always_bar = true;
        cui_scroll_begin(ctx, &so);
        memset(&body, 0, sizeof body);
        body.id = "preferences-body-content";
        body.dir = CUI_COLUMN;
        body.width = CUI_FILL;
        body.gap = 12.0f;
        body.pad_right = 10.0f; /* leave the scrollbar its own gutter */
        cui_box_begin(ctx, &body);
        switch (page) {
        case YAMD_PREF_PAGE_GENERAL: pref_page_general(shell, ctx); break;
        case YAMD_PREF_PAGE_APPEARANCE: pref_page_appearance(shell, ctx); break;
        case YAMD_PREF_PAGE_EDITOR: pref_page_editor(shell, ctx); break;
        case YAMD_PREF_PAGE_MARKDOWN: pref_page_markdown(shell, ctx); break;
        case YAMD_PREF_PAGE_FILES: pref_page_files(shell, ctx); break;
        case YAMD_PREF_PAGE_IMAGE: pref_page_image(shell, ctx, doc); break;
        case YAMD_PREF_PAGE_EXPORT: pref_page_export(shell, ctx); break;
        case YAMD_PREF_PAGE_SPELLING: pref_page_spelling(shell, ctx); break;
        case YAMD_PREF_PAGE_SHORTCUTS: pref_page_shortcuts(shell, ctx); break;
        default: break;
        }
        cui_box_end(ctx);
        cui_scroll_end(ctx);
        cui_box_end(ctx);
    }

    cui_dialog_footer_begin(ctx);
    if (page == YAMD_PREF_PAGE_IMAGE && doc_scope) {
        memset(&cb, 0, sizeof cb);
        cb.disabled = ro != 0;
        if (cui_button_ex(ctx, YAMD_T("Clear document overrides"), &cb)) {
            shell->preferences_clear_pending = 1;
            shell->preferences_open = false;
            shell->preferences_refocus = 1;
        }
    }
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("Close"), &cb)) {
        shell->preferences_clear_pending = 0;
        shell->preferences_open = false;
        shell->preferences_refocus = 1;
    }
    memset(&cb, 0, sizeof cb);
    cb.variant = CUI_BUTTON_PRIMARY;
    cb.disabled = (page == YAMD_PREF_PAGE_IMAGE && doc_scope && ro) ? 1 : 0;
    if (cui_button_ex(ctx, YAMD_T("Save"), &cb)) {
        shell->preferences_clear_pending = 0;
        shell->preferences_save_page = page;
        shell->preferences_save_pending = 1;
        shell->preferences_open = false;
        shell->preferences_refocus = 1;
    }
    cui_dialog_footer_end(ctx);
    cui_pop_id(ctx);
    cui_dialog_end(ctx);
}

/* Result of a Test upload (FR-IMG-008, docs/03 §3.9.13): a modal showing
 * the returned address or the tool error. Cancelled runs open no result. */
/* ---- about dialog ------------------------------------------------------- */

/* The mark for the dialog's background theme. The decoded picture is cached
 * in the shell and rebuilt when the theme changes (or the adapter changes). */
static yamd_ui_image shell_about_logo(yamd_shell *shell, yamd_ui *ui, int dark) {
    const char *svg;
    size_t len;
    yamd_image *img;

    if (shell->about_logo != YAMD_UI_IMAGE_NONE && shell->about_logo_dark == dark &&
        shell->about_logo_ui == ui)
        return shell->about_logo;
    if (shell->about_logo != YAMD_UI_IMAGE_NONE && shell->about_logo_ui)
        yamd_ui_image_destroy(shell->about_logo_ui, shell->about_logo);
    shell->about_logo = YAMD_UI_IMAGE_NONE;
    shell->about_logo_ui = NULL;
    shell->about_logo_dark = -1;
    svg = dark ? k_yamd_mark_on_dark_svg : k_yamd_mark_on_light_svg;
    len = dark ? sizeof k_yamd_mark_on_dark_svg - 1 : sizeof k_yamd_mark_on_light_svg - 1;
    img = yamd_svg_decode_fitted((const unsigned char *)svg, len, 128, 128);
    if (!img) return YAMD_UI_IMAGE_NONE;
    shell->about_logo = yamd_ui_image_create(ui, (int)img->width, (int)img->height, img->pixels);
    yamd_image_free(img);
    if (shell->about_logo == YAMD_UI_IMAGE_NONE) return YAMD_UI_IMAGE_NONE;
    shell->about_logo_ui = ui;
    shell->about_logo_dark = dark;
    return shell->about_logo;
}

/* One label/value row of the About dialog's facts. */
static void about_fact(cui_ctx *ctx, const char *label, const char *value) {
    cui_box row;
    cui_text_opts lo, vo;

    memset(&row, 0, sizeof row);
    row.dir = CUI_ROW;
    row.gap = 12;
    row.width = CUI_FILL;
    cui_box_begin(ctx, &row);
    memset(&lo, 0, sizeof lo);
    lo.color = CUI_COLOR_TEXT_SECONDARY;
    lo.width = CUI_PX(96);
    cui_text_ex(ctx, label, &lo);
    memset(&vo, 0, sizeof vo);
    cui_text_ex(ctx, value, &vo);
    cui_box_end(ctx);
}

/* One label/link row of the About dialog's facts. The value is a link-styled
 * button: clicking it (or activating it from the keyboard) opens the address
 * in the desktop's default handler. */
static void about_fact_link(yamd_ui *ui, cui_ctx *ctx, const char *label, const char *url) {
    cui_box row;
    cui_text_opts lo;
    cui_button_opts bo;

    memset(&row, 0, sizeof row);
    row.dir = CUI_ROW;
    row.gap = 12;
    row.width = CUI_FILL;
    row.align = CUI_ALIGN_CENTER;
    cui_box_begin(ctx, &row);
    memset(&lo, 0, sizeof lo);
    lo.color = CUI_COLOR_TEXT_SECONDARY;
    lo.width = CUI_PX(96);
    cui_text_ex(ctx, label, &lo);
    memset(&bo, 0, sizeof bo);
    bo.variant = CUI_BUTTON_LINK;
    bo.height = CUI_PX(20);
    bo.tooltip = YAMD_T("Open the YaMD repository in your browser");
    if (cui_button_ex(ctx, url, &bo)) yamd_ui_open_url(ui, url);
    cui_box_end(ctx);
}

/* Help > About YaMD: the app's logo, name and purpose, then the versions it
 * is built from and the address of its source repository. The logo
 * (images/logo.svg) is self-coloured, so the same artwork is used on the
 * light and dark dialog themes. */
static void build_about_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts cb;
    cui_box row, logo_box, col;
    yamd_ui_image logo;
    char version[64];

    if (!shell->about_open) return;
    memset(&opts, 0, sizeof opts);
    opts.width = 440;
    if (!cui_dialog_begin(ctx, YAMD_T("About YaMD"), &shell->about_open, &opts)) return;
    if (!shell->about_open) {
        cui_dialog_end(ctx);
        return;
    }
    cui_push_id(ctx, "about");
    /* The mark contrasts with the surface it sits on: the dialog is drawn by
     * CUI, so follow CUI's active theme rather than the document's. */
    logo = shell_about_logo(shell, ui, cui_get_theme_mode(ctx) == CUI_THEME_DARK ? 1 : 0);

    memset(&row, 0, sizeof row);
    row.id = "brand";
    row.dir = CUI_ROW;
    row.align = CUI_ALIGN_CENTER;
    row.gap = 16;
    row.width = CUI_FILL;
    cui_box_begin(ctx, &row);
    memset(&logo_box, 0, sizeof logo_box);
    logo_box.id = "logo";
    logo_box.width = CUI_PX(72);
    logo_box.height = CUI_PX(72);
    cui_box_begin(ctx, &logo_box);
    if (logo != YAMD_UI_IMAGE_NONE) yamd_ui_image_draw(ui, logo, 72.0f, 72.0f);
    cui_box_end(ctx);
    memset(&col, 0, sizeof col);
    col.id = "info";
    col.gap = 4;
    col.width = CUI_FILL;
    cui_box_begin(ctx, &col);
    cui_heading(ctx, "YaMD", 2);
    snprintf(version, sizeof version, YAMD_T("Version %s"), YAMD_VERSION_STRING);
    cui_muted(ctx, version);
    cui_secondary(ctx, YAMD_T("A Markdown editor for the desktop, built in C on CUI."));
    cui_box_end(ctx);
    cui_box_end(ctx);

    cui_separator(ctx);
    about_fact(ctx, YAMD_T("Version"), YAMD_VERSION_STRING);
    about_fact(ctx, YAMD_T("CUI"), YAMD_CUI_VERSION_STRING);
    about_fact_link(ui, ctx, YAMD_T("GitHub"), YAMD_REPO_URL);

    cui_dialog_footer_begin(ctx);
    memset(&cb, 0, sizeof cb);
    cb.variant = CUI_BUTTON_PRIMARY;
    if (cui_button_ex(ctx, YAMD_T("Close"), &cb)) shell->about_open = false;
    cui_dialog_footer_end(ctx);
    cui_pop_id(ctx);
    cui_dialog_end(ctx);
}

/* View > Open Diagram in Board / diagram block right-click: opens a flowchart
 * on CUI's interactive board for pan/zoom/minimap browsing of large graphs. */
static void build_diagram_board_dialog(yamd_shell *shell, yamd_ui *ui) {
    enum { MAX_B_ITEMS = 512, MAX_B_LINKS = 1024 };
    yamd_ui_board_item uitems[MAX_B_ITEMS];
    yamd_ui_board_link ulinks[MAX_B_LINKS];
    yamd_diag_board_model *m = &shell->diagram_board;
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts cb;
    cui_box bar;
    yamd_ui_board_opts bo;
    float vw, content_w, content_h;
    int nitems, nlinks, i, want_reset = 0, want_fit = 0, want_close = 0;
    cui_vec2 vps;

    if (!shell->diagram_board_open) return;
    vps = cui_viewport_size(ctx);
    vw = vps.x - 120.0f;
    if (vw > 1200.0f) vw = 1200.0f;
    if (vw < 280.0f) vw = 280.0f;

    memset(&opts, 0, sizeof opts);
    opts.width = vw + 48.0f;
    if (!cui_dialog_begin(ctx, YAMD_T("Diagram Board"), &shell->diagram_board_open, &opts)) {
        if (!shell->diagram_board_open) yamd_diag_board_free(m);
        return;
    }
    if (!shell->diagram_board_open) {
        cui_dialog_end(ctx);
        yamd_diag_board_free(m);
        return;
    }
    if (m->item_count <= 0) {
        shell->diagram_board_open = false;
        cui_dialog_end(ctx);
        yamd_diag_board_free(m);
        return;
    }

    /* Toolbar first: it decides want_reset/want_fit for this frame, so both
     * the position reset and the uitems snapshot must come after it. */
    memset(&bar, 0, sizeof bar);
    bar.id = "diagram-board-bar";
    bar.dir = CUI_ROW;
    bar.align = CUI_ALIGN_CENTER;
    bar.gap = 14;
    bar.width = CUI_FILL;
    cui_box_begin(ctx, &bar);
    {
        bool am = shell->diagram_board_allow_move;
        if (cui_checkbox_ex(ctx, YAMD_T("Allow Moving Nodes"), &am, NULL))
            shell->diagram_board_allow_move = am ? 1 : 0;
    }
    memset(&cb, 0, sizeof cb);
    cb.variant = CUI_BUTTON_SECONDARY;
    if (cui_button_ex(ctx, YAMD_T("Fit to Window"), &cb)) want_fit = 1;
    memset(&cb, 0, sizeof cb);
    cb.variant = CUI_BUTTON_SECONDARY;
    if (cui_button_ex(ctx, YAMD_T("Reset Positions"), &cb)) want_reset = 1;
    shell->diagram_board_reset_btn_id = (unsigned long long)cui_last_id(ctx);
    cui_muted(ctx, YAMD_T("Scroll to zoom, drag canvas to pan"));
    cui_box_end(ctx);

    /* Apply reset before snapshotting positions into uitems and computing the
     * content bounds; otherwise the stale uitems below would overwrite m right
     * back with the dragged positions on the same frame. */
    if (want_reset) {
        yamd_diag_board_reset_positions(m);
        want_fit = 1;
    }

    yamd_diag_board_recompute_bounds(m);
    nitems = m->item_count < MAX_B_ITEMS ? m->item_count : MAX_B_ITEMS;
    nlinks = m->link_count < MAX_B_LINKS ? m->link_count : MAX_B_LINKS;
    for (i = 0; i < nitems; i++) {
        memset(&uitems[i], 0, sizeof uitems[i]);
        uitems[i].id = m->items[i].id;
        uitems[i].x = m->items[i].x;
        uitems[i].y = m->items[i].y;
        uitems[i].w = m->items[i].w;
        uitems[i].h = m->items[i].h;
        uitems[i].text = m->items[i].text;
        uitems[i].font_size = m->items[i].font_size;
        uitems[i].shape = m->items[i].shape;
        uitems[i].is_group_pin = m->items[i].is_group_pin;
        uitems[i].movable = 1;
    }
    for (i = 0; i < nlinks; i++) {
        memset(&ulinks[i], 0, sizeof ulinks[i]);
        ulinks[i].id = m->links[i].id;
        ulinks[i].from = m->links[i].from;
        ulinks[i].to = m->links[i].to;
        ulinks[i].label = m->links[i].label;
        ulinks[i].dashed = m->links[i].dashed;
        ulinks[i].start_arrow = m->links[i].start_arrow;
        ulinks[i].end_arrow = m->links[i].end_arrow;
    }

    content_w = m->max_x - m->min_x;
    content_h = m->max_y - m->min_y;
    if (content_w < 1.0f) content_w = 1.0f;
    if (content_h < 1.0f) content_h = 1.0f;

    memset(&bo, 0, sizeof bo);
    bo.content[0] = m->min_x;
    bo.content[1] = m->min_y;
    bo.content[2] = content_w;
    bo.content[3] = content_h;
    bo.view[0] = shell->diagram_board_view[0];
    bo.view[1] = shell->diagram_board_view[1];
    bo.view[2] = shell->diagram_board_view[2];
    bo.min_zoom = 0.06f;
    bo.max_zoom = 4.0f;
    bo.allow_move = shell->diagram_board_allow_move ? 1 : 0;
    bo.minimap = 1;
    bo.fit_requested = shell->diagram_board_fit_request || want_fit;

    yamd_ui_board_draw(ui, "yamd-diagram-board", uitems, nitems, ulinks, nlinks, &bo);

    shell->diagram_board_view[0] = bo.view[0];
    shell->diagram_board_view[1] = bo.view[1];
    shell->diagram_board_view[2] = bo.view[2];
    shell->diagram_board_fit_request = bo.fit_requested;
    for (i = 0; i < nitems; i++) {
        m->items[i].x = uitems[i].x;
        m->items[i].y = uitems[i].y;
    }

    cui_dialog_footer_begin(ctx);
    memset(&cb, 0, sizeof cb);
    cb.variant = CUI_BUTTON_PRIMARY;
    if (cui_button_ex(ctx, YAMD_T("Close"), &cb)) want_close = 1;
    cui_dialog_footer_end(ctx);
    cui_dialog_end(ctx);

    if (want_close) shell->diagram_board_open = false;
    if (!shell->diagram_board_open) yamd_diag_board_free(m);
}

/* Help > Check for Updates...: mirrors the app's update job. Checking shows
 * a spinner; an available release shows its notes and a Download Update
 * button; downloading shows the transfer progress with Cancel; a verified
 * installer offers Restart and Install; failures show the reason with Try
 * Again. */
static void build_update_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts cb;

    if (!shell->update_open) return;
    memset(&opts, 0, sizeof opts);
    opts.width = 520;
    if (!cui_dialog_begin(ctx, YAMD_T("Check for Updates"), &shell->update_open, &opts)) return;
    if (!shell->update_open) {
        cui_dialog_end(ctx);
        return;
    }
    cui_push_id(ctx, "update");
    switch (shell->update_state) {
    case YAMD_UPDATE_UI_CHECKING: {
        cui_box row;
        memset(&row, 0, sizeof row);
        row.id = "update-checking";
        row.dir = CUI_ROW;
        row.align = CUI_ALIGN_CENTER;
        row.gap = 12;
        row.width = CUI_FILL;
        cui_box_begin(ctx, &row);
        cui_spinner_ex(ctx, 20, NULL);
        cui_text_ex(ctx, YAMD_T("Checking for updates..."), NULL);
        cui_box_end(ctx);
        break;
    }
    case YAMD_UPDATE_UI_UP_TO_DATE:
        cui_text_ex(ctx,
                    shell->update_message[0] ? shell->update_message
                                             : YAMD_T("YaMD is up to date."),
                    NULL);
        break;
    case YAMD_UPDATE_UI_AVAILABLE: {
        char head[160];
        if (shell->update_version[0])
            snprintf(head, sizeof head, YAMD_T("YaMD %s is available."), shell->update_version);
        else
            snprintf(head, sizeof head, "%s", YAMD_T("A new version is available."));
        cui_text_ex(ctx, head, NULL);
        if (shell->update_notes[0]) {
            cui_scroll_opts so;
            cui_markdown_opts mo;
            memset(&so, 0, sizeof so);
            so.id = "update-notes";
            so.width = CUI_FILL;
            so.height = CUI_PX(200);
            so.fade_edges = true;
            so.always_bar = true;
            cui_scroll_begin(ctx, &so);
            memset(&mo, 0, sizeof mo);
            mo.width = CUI_FILL;
            (void)cui_markdown_ex(ctx, "update-notes-text", shell->update_notes, &mo);
            cui_scroll_end(ctx);
        }
        if (shell->update_message[0]) cui_muted(ctx, shell->update_message);
        break;
    }
    case YAMD_UPDATE_UI_DOWNLOADING: {
        cui_progress_opts po;
        float value = shell->update_progress < 0 ? 0.0f : (float)shell->update_progress;
        if (value > 1.0f) value = 1.0f;
        cui_text_ex(ctx, YAMD_T("Downloading the update..."), NULL);
        memset(&po, 0, sizeof po);
        po.label = YAMD_T("Download");
        po.show_value = true;
        po.indeterminate = shell->update_progress < 0;
        po.width = CUI_FILL;
        po.height = 8;
        cui_progress_ex(ctx, value, &po);
        if (shell->update_message[0]) cui_muted(ctx, shell->update_message);
        break;
    }
    case YAMD_UPDATE_UI_READY:
        cui_text_ex(ctx,
                    shell->update_message[0]
                        ? shell->update_message
                        : YAMD_T("The update has been downloaded. Restart YaMD to finish installing."),
                    NULL);
        break;
    case YAMD_UPDATE_UI_ERROR:
    default:
        if (shell->update_message[0]) {
            cui_alert_opts ao;
            memset(&ao, 0, sizeof ao);
            ao.tone = CUI_TONE_DANGER;
            ao.description = shell->update_message;
            (void)cui_alert_ex(ctx, YAMD_T("Update failed"), &ao);
        }
        break;
    }
    cui_dialog_footer_begin(ctx);
    if (shell->update_state == YAMD_UPDATE_UI_AVAILABLE && shell->update_can_download) {
        memset(&cb, 0, sizeof cb);
        cb.variant = CUI_BUTTON_PRIMARY;
        if (cui_button_ex(ctx, YAMD_T("Download Update"), &cb)) shell->update_download_pending = 1;
    }
    if (shell->update_state == YAMD_UPDATE_UI_DOWNLOADING) {
        memset(&cb, 0, sizeof cb);
        if (cui_button_ex(ctx, YAMD_T("Cancel"), &cb)) shell->update_cancel_pending = 1;
    }
    if (shell->update_state == YAMD_UPDATE_UI_READY) {
        memset(&cb, 0, sizeof cb);
        cb.variant = CUI_BUTTON_PRIMARY;
        if (cui_button_ex(ctx, YAMD_T("Restart and Install"), &cb)) shell->update_apply_pending = 1;
    }
    if (shell->update_state == YAMD_UPDATE_UI_ERROR) {
        memset(&cb, 0, sizeof cb);
        if (cui_button_ex(ctx, YAMD_T("Try Again"), &cb)) shell->update_retry_pending = 1;
    }
    if (shell->update_state != YAMD_UPDATE_UI_DOWNLOADING) {
        memset(&cb, 0, sizeof cb);
        if (cui_button_ex(ctx, YAMD_T("Close"), &cb)) shell->update_open = false;
    }
    cui_dialog_footer_end(ctx);
    cui_pop_id(ctx);
    cui_dialog_end(ctx);
}

static void build_upload_result_dialog(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_dialog_opts opts;
    cui_button_opts cb;

    if (!shell->upload_result_open) return;
    memset(&opts, 0, sizeof opts);
    opts.width = 640;
    opts.no_close_button = true;
    opts.description = shell->upload_result_text;
    if (!cui_dialog_begin(ctx, YAMD_T("Test Upload Result"), &shell->upload_result_open, &opts)) return;
    if (!shell->upload_result_open) {
        cui_dialog_end(ctx);
        return;
    }
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE)) shell->upload_result_open = false;
    cui_push_id(ctx, "upload-result");
    cui_dialog_footer_begin(ctx);
    memset(&cb, 0, sizeof cb);
    if (cui_button_ex(ctx, YAMD_T("Close"), &cb)) shell->upload_result_open = false;
    cui_dialog_footer_end(ctx);
    cui_pop_id(ctx);
    cui_dialog_end(ctx);
}

static void build_emoji_popup(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_overlay_opts oo;
    char label[160];
    float w = 220.0f, row_h = 22.0f;
    float x = shell->canvas_x + 24.0f, y = shell->canvas_y + 64.0f;
    float h;
    int i;
    if (shell->emoji_count <= 0) return;
    h = row_h * (float)shell->emoji_count + 8.0f;
    memset(&oo, 0, sizeof oo);
    cui_overlay_begin(ctx, "emoji-completion", x, y, w, h, &oo);
    for (i = 0; i < shell->emoji_count; i++) {
        snprintf(label, sizeof label, "%s  :%s:", shell->emoji_utf8[i], shell->emoji_names[i]);
        cui_label(ctx, label);
        yamd_ui_record_text(ui, label, strlen(label), x + 8.0f,
                            y + 6.0f + (float)i * row_h, 13.0f);
    }
    cui_overlay_end(ctx);
}

/* FR-CMD-006: leading icon for each slash-menu catalog entry. The icons are
 * from the bundled CUI Lucide subset so every row has the same 16pt optical
 * weight and aligns with its label. */
static const char *slash_icon_for_kind(yamd_slash_kind kind) {
    switch (kind) {
    case YAMD_SLASH_TABLE: return CUI_ICON_GRID_3X3;
    case YAMD_SLASH_MATH_BLOCK: return CUI_ICON_PERCENT;
    case YAMD_SLASH_CODE_BLOCK: return CUI_ICON_CODE;
    case YAMD_SLASH_QUOTE: return CUI_ICON_MESSAGE_SQUARE;
    case YAMD_SLASH_CALLOUT_NOTE: return CUI_ICON_INFO;
    case YAMD_SLASH_CALLOUT_TIP: return CUI_ICON_SPARKLES;
    case YAMD_SLASH_CALLOUT_IMPORTANT: return CUI_ICON_STAR;
    case YAMD_SLASH_CALLOUT_WARNING: return CUI_ICON_TRIANGLE_ALERT;
    case YAMD_SLASH_CALLOUT_CAUTION: return CUI_ICON_CIRCLE_ALERT;
    case YAMD_SLASH_DIAGRAM_FLOW: return CUI_ICON_GIT_BRANCH;
    case YAMD_SLASH_DIAGRAM_SEQUENCE: return CUI_ICON_ARROW_RIGHT;
    case YAMD_SLASH_DIAGRAM_PIE: return CUI_ICON_CHART_PIE;
    case YAMD_SLASH_DIVIDER: return CUI_ICON_MINUS;
    case YAMD_SLASH_TASK_LIST: return CUI_ICON_LIST_CHECKS;
    default: return CUI_ICON_FILE_TEXT;
    }
}

/* Width of the slash-menu card: the longest catalog title plus its icon, gap
 * and button padding; empty-state and footer strings are included so they fit
 * on one line too. The card no longer takes the old fixed 320pt width, which
 * left a large blank gutter to the right of every row. */
static float slash_popup_width(cui_ctx *ctx) {
    const cui_theme *theme = cui_theme_get(ctx);
    const yamd_slash_item *cat;
    const char *t;
    float label_fs = theme->text_body * theme->font_scale;
    float small_fs = theme->text_sm * theme->font_scale;
    float content = 0.0f, tw, w;
    size_t i, n = 0;
    cat = yamd_slash_catalog(&n);
    for (i = 0; i < n; i++) {
        t = YAMD_T(cat[i].en_title);
        tw = cui_measure_text(ctx, CUI_FONT_MEDIUM, label_fs, t, (int)strlen(t)).width;
        if (tw > content) content = tw;
    }
    content += 16.0f + 6.0f + 28.0f; /* icon + gap + button horizontal padding */
    t = YAMD_T("No matching blocks");
    tw = cui_measure_text(ctx, CUI_FONT_BODY, label_fs, t, (int)strlen(t)).width + 20.0f;
    if (tw > content) content = tw;
    t = YAMD_T("Enter to insert, Esc to close");
    tw = cui_measure_text(ctx, CUI_FONT_BODY, small_fs, t, (int)strlen(t)).width + 20.0f;
    if (tw > content) content = tw;
    w = ceilf(content) + 8.0f + 2.0f; /* card inset (4pt x 2) + border slack */
    if (w < 128.0f) w = 128.0f;
    if (w > 320.0f) w = 320.0f;
    return w;
}

/* FR-CMD-006: non-modal slash-menu overlay anchored at the caret. Rows come
 * from app.c (slash_match_indices / count); a click only records the absolute
 * match rank, and app.c commits after the frame. Width fits the longest item. */
static void build_slash_popup(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_overlay_opts oo;
    const yamd_slash_item *cat = yamd_slash_catalog(NULL);
    float w = 320.0f, row_h = 30.0f, h, x, y;
    double cx = 0.0, cy = 0.0, ch = 0.0;
    int rows, start, i, vis;
    if (!shell->slash_open) return;
    w = slash_popup_width(ctx);
    rows = shell->slash_match_count > 0 ? shell->slash_match_count : 1;
    if (rows > 10) rows = 10;
    h = 8.0f + (float)rows * row_h + 28.0f;
    if (h < 64.0f) h = 64.0f;
    if (h > 380.0f) h = 380.0f;
    x = shell->canvas_x + 24.0f;
    y = shell->canvas_y + 64.0f;
    if (shell->render && yamd_doc_view_caret(&shell->view, shell->view.caret, &cx, &cy,
                                             &ch) == 0) {
        x = shell->canvas_x + (float)cx;
        y = shell->canvas_y + (float)(cy - yamd_doc_view_scroll_y(&shell->view)) + 22.0f;
        if (y + h > shell->canvas_y + shell->canvas_h - 8.0f && cy > (double)h + 8.0)
            y = shell->canvas_y + (float)(cy - yamd_doc_view_scroll_y(&shell->view)) - h - 4.0f;
    } else if (!shell->render) {
        x = shell->canvas_x + shell->editor.caret_x;
        y = shell->canvas_y + shell->editor.caret_y + shell->editor.caret_h + 4.0f;
    }
    if (shell->canvas_w > 0.0f && x + w > shell->canvas_x + shell->canvas_w - 8.0f)
        x = shell->canvas_x + shell->canvas_w - w - 8.0f;
    if (x < shell->canvas_x + 8.0f) x = shell->canvas_x + 8.0f;
    if (shell->canvas_h > 0.0f && y + h > shell->canvas_y + shell->canvas_h - 8.0f)
        y = shell->canvas_y + shell->canvas_h - h - 8.0f;
    if (y < shell->canvas_y + 8.0f) y = shell->canvas_y + 8.0f;
    shell->slash_popup_x = x;
    shell->slash_popup_y = y;
    shell->slash_popup_w = w;
    shell->slash_popup_h = h;
    start = shell->slash_selected >= 10 ? shell->slash_selected - 9 : 0;
    if (start > shell->slash_match_count) start = shell->slash_match_count > 0 ? shell->slash_match_count - 1 : 0;
    vis = shell->slash_match_count - start;
    if (vis > 10) vis = 10;
    if (vis < 0) vis = 0;
    shell->slash_visible_count = vis;
    memset(&oo, 0, sizeof oo);
    cui_overlay_begin(ctx, "slash-menu", x, y, w, h, &oo);
    {
        /* One surface card holds the whole menu: header-less list rows sit on
         * the card (not as a stack of independent pill buttons) and the hint
         * belongs inside the card's bottom edge. Width fits the longest menu
         * item; rows stay 30pt high with a 4pt inset so row centers and click
         * hit-testing are unchanged. */
        cui_box card;
        memset(&card, 0, sizeof card);
        card.id = "slash-menu-card";
        card.dir = CUI_COLUMN;
        card.gap = 0.0f;
        card.pad = 4.0f;
        card.bg = CUI_COLOR_SURFACE;
        card.border = 1.0f;
        card.border_color = CUI_COLOR_BORDER;
        card.radius = 10.0f;
        card.elevation = CUI_ELEVATION_FLOATING;
        card.width = CUI_FILL;
        card.height = CUI_FILL;
        cui_box_begin(ctx, &card);
        cui_push_id(ctx, "slash-menu");
        if (shell->slash_match_count == 0) {
            const char *none = YAMD_T("No matching blocks");
            cui_box empty;
            memset(&empty, 0, sizeof empty);
            empty.id = "slash-menu-empty";
            empty.dir = CUI_ROW;
            empty.width = CUI_FILL;
            empty.height = CUI_PX(row_h);
            empty.pad_x = 10.0f;
            empty.align = CUI_ALIGN_CENTER;
            cui_box_begin(ctx, &empty);
            cui_secondary(ctx, none);
            cui_box_end(ctx);
            yamd_ui_record_text(ui, none, strlen(none), x + 10.0f, y + 10.0f, 13.0f);
        }
        for (i = 0; i < vis; i++) {
            int rank = start + i;
            int dir = (rank >= 0 && rank < 64) ? shell->slash_match_indices[rank] : -1;
            const char *title, *en;
            char label[280], shown[200];
            float ry = y + 4.0f + (float)i * row_h;
            if (dir < 0 || dir >= (int)YAMD_SLASH_KIND_COUNT) continue;
            en = cat[dir].en_title;
            title = YAMD_T(en);
            snprintf(shown, sizeof shown, "%s", title);
            snprintf(label, sizeof label, "%s###slash-%d", shown, rank);
            {
                cui_button_opts bo;
                memset(&bo, 0, sizeof bo);
                bo.variant = CUI_BUTTON_GHOST;
                bo.full_width = true;
                bo.align_start = true;
                bo.icon = slash_icon_for_kind(cat[dir].kind);
                bo.height = CUI_PX(row_h);
                bo.selected = rank == shell->slash_selected;
                if (cui_button_ex(ctx, label, &bo))
                    shell->slash_commit_index = rank;
            }
            yamd_ui_record_text(ui, title, strlen(title), x + 10.0f, ry + 2.0f, 13.0f);
            if (strcmp(title, en) != 0)
                yamd_ui_record_text(ui, en, strlen(en), x + 10.0f, ry + 15.0f, 11.0f);
        }
        {
            const char *hint = YAMD_T("Enter to insert, Esc to close");
            cui_box footer;
            memset(&footer, 0, sizeof footer);
            footer.id = "slash-menu-hint";
            footer.dir = CUI_ROW;
            footer.width = CUI_FILL;
            footer.height = CUI_PX(28.0f);
            footer.pad_x = 10.0f;
            footer.align = CUI_ALIGN_CENTER;
            cui_box_begin(ctx, &footer);
            cui_muted(ctx, hint);
            cui_box_end(ctx);
            yamd_ui_record_text(ui, hint, strlen(hint), x + 10.0f, y + h - 22.0f, 11.0f);
        }
        cui_pop_id(ctx);
        cui_box_end(ctx);
    }
    cui_overlay_end(ctx);
}

/* FR-MD-026: non-modal `[[` document/section picker. Rows are prepared by
 * app.c into shell->wiki_label/detail; clicking only records wiki_chosen and
 * the app commits after yamd_shell_build returns. */
static void build_wiki_picker(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_overlay_opts oo;
    float w = 340.0f;
    int shown = shell->wiki_match_count - shell->wiki_window_start;
    float h, x, y, row_h = 30.0f;
    int i;
    if (shown > 12) shown = 12;
    if (shown < 0) shown = 0;
    h = 56.0f + (float)shown * row_h;
    if (h < 120.0f) h = 120.0f;
    if (h > 380.0f) h = 380.0f;
    x = shell->canvas_x + 24.0f;
    y = shell->canvas_y + 64.0f;
    if (shell->canvas_w > 0.0f && x + w > shell->canvas_x + shell->canvas_w - 8.0f)
        x = shell->canvas_x + shell->canvas_w - w - 8.0f;
    if (x < shell->canvas_x + 8.0f) x = shell->canvas_x + 8.0f;
    if (shell->canvas_h > 0.0f && y + h > shell->canvas_y + shell->canvas_h - 8.0f)
        y = shell->canvas_y + shell->canvas_h - h - 8.0f;
    if (y < shell->canvas_y + 8.0f) y = shell->canvas_y + 8.0f;
    memset(&oo, 0, sizeof oo);
    cui_overlay_begin(ctx, "wiki-picker", x, y, w, h, &oo);
    cui_label(ctx, YAMD_T("Link to document or section"));
    yamd_ui_record_text(ui, YAMD_T("Link to document or section"),
                        strlen(YAMD_T("Link to document or section")), x + 8.0f, y + 6.0f,
                        13.0f);
    if (shell->wiki_match_count == 0) {
        cui_label(ctx, YAMD_T("No matching documents or sections"));
        yamd_ui_record_text(ui, YAMD_T("No matching documents or sections"),
                            strlen(YAMD_T("No matching documents or sections")), x + 8.0f,
                            y + 28.0f, 13.0f);
    }
    for (i = 0; i < shown; i++) {
        int rank = shell->wiki_window_start + i;
        char label[280];
        float ry = y + 28.0f + (float)i * row_h;
        const char *lbl = shell->wiki_label[i][0] ? shell->wiki_label[i] : "(?)";
        snprintf(label, sizeof label, "%s##wiki-%d", lbl, rank);
        if (cui_button(ctx, label, .full_width = true)) shell->wiki_chosen = rank;
        yamd_ui_record_text(ui, lbl, strlen(lbl), x + 8.0f, ry + 2.0f, 13.0f);
        if (shell->wiki_detail[i][0]) {
            yamd_ui_record_text(ui, shell->wiki_detail[i],
                                strlen(shell->wiki_detail[i]), x + 8.0f, ry + 15.0f,
                                11.0f);
        }
    }
    if (y + h - 22.0f > y + 6.0f) {
        const char *hint = YAMD_T("Enter to insert, Esc to close");
        cui_label(ctx, hint);
        yamd_ui_record_text(ui, hint, strlen(hint), x + 8.0f, y + h - 22.0f, 11.0f);
    }
    cui_overlay_end(ctx);
}

static void build_selection_toolbar(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_overlay_opts oo;
    float x = shell->canvas_x + 24.0f, y = shell->canvas_y + 8.0f;
    if (!shell->selection_toolbar_on || !doc || !yamd_doc_has_selection(doc) ||
        yamd_doc_readonly(doc)) {
        shell->toolbar_visible = 0;
        return;
    }
    memset(&oo, 0, sizeof oo);
    cui_overlay_begin(ctx, "selection-toolbar", x, y, 120.0f, 172.0f, &oo);
    if (cui_button(ctx, "Bold", .full_width = true)) shell->toolbar_cmd = YAMD_CMD_BOLD;
    if (cui_button(ctx, "Italic", .full_width = true)) shell->toolbar_cmd = YAMD_CMD_ITALIC;
    if (cui_button(ctx, "Strike", .full_width = true)) shell->toolbar_cmd = YAMD_CMD_STRIKE;
    if (cui_button(ctx, "Code", .full_width = true)) shell->toolbar_cmd = YAMD_CMD_CODE;
    if (cui_button(ctx, "Link", .full_width = true)) shell->toolbar_cmd = YAMD_CMD_LINK;
    cui_overlay_end(ctx);
    shell->toolbar_visible = 1;
}

/* Ranges up to 256 KiB cost well under a millisecond to count and run inline so
 * the label appears on the very first frame; larger ranges go to the worker. */
#define SHELL_STATS_SMALL_SYNC 262144u

static void build_status_bar(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    const yamd_doc *doc = frame->doc;
    const char *status = frame->status;
    char left[128];
    int line = 1, col = 1;
    /* The document's line index, not a scan from the start of the buffer: the
     * scan is O(caret), which is the whole file when the caret sits at the end
     * - 33 ms per frame on the 10 MB document, in the status bar alone
     * (TC-LAY-013). */
    yamd_doc_line_col(doc, doc->caret, &line, &col);
    snprintf(left, sizeof left, YAMD_T("Ln %d, Col %d"), line, col);

    cui_status_bar_begin(ctx, "status", NULL);
    cui_status_bar_text_ex(ctx, left, NULL);
    cui_status_bar_text_ex(ctx, status && status[0] ? status : "", NULL);
    {
        int wpm = shell->status_reading_wpm > 0 ? shell->status_reading_wpm : 400;
        const char *lang = yamd_i18n_language();
        double now = yamd_clock_now();
        size_t a = 0, b = doc->len, range_len;
        int tab_changed = (shell->stats_tab_id != frame->active_tab_id);
        int key_changed;
        if (yamd_doc_has_selection(doc) && yamd_doc_selection(doc, &a, &b)) {
            if (a > doc->len) a = doc->len;
            if (b > doc->len) b = doc->len;
            if (b < a) b = a;
        } else {
            a = 0;
            b = doc->len;
        }
        range_len = b - a;
        key_changed = (shell->stats_wpm != wpm || shell->stats_serial != doc->edit_serial ||
                       shell->stats_len != doc->len || shell->stats_caret != doc->caret ||
                       shell->stats_anchor != doc->anchor);
        if (tab_changed || key_changed) {
            /* First frame and tab switches fill the label on the spot (the
             * single-pass scan is ~43 ms even on 10 MB); keystrokes after that
             * keep a 0.4s trailing-idle debounce so no edit frame pays a scan. */
            shell->stats_tab_id = frame->active_tab_id;
            shell->stats_wpm = wpm;
            shell->stats_serial = doc->edit_serial;
            shell->stats_len = doc->len;
            shell->stats_caret = doc->caret;
            shell->stats_anchor = doc->anchor;
            shell->stats_dirty = 1;
            shell->stats_next_due = tab_changed ? now : now + 0.4;
        }
        if (!shell->stats_cache_valid && !shell->stats_label[0] && !shell->stats_dirty) {
            shell->stats_dirty = 1;
            shell->stats_next_due = now;
        }
        if (strcmp(shell->stats_lang_id, lang) != 0 && shell->stats_cache_valid &&
            !shell->stats_dirty) {
            /* Runtime language switch only re-labels cached counts. */
            snprintf(shell->stats_label, sizeof shell->stats_label,
                     YAMD_T("words: %zu, chars: %zu"), shell->stats_cache_words,
                     shell->stats_cache_chars);
            snprintf(shell->stats_lang_id, sizeof shell->stats_lang_id, "%s", lang);
        }
        if (shell->stats_dirty &&
            (tab_changed || range_len < SHELL_STATS_SMALL_SYNC || now >= shell->stats_next_due)) {
            const char *text = yamd_doc_text(doc);
            yamd_text_stats st;
            shell->stats_next_due = now + 0.4;
            if (text && yamd_text_count_stats(text + a, range_len, wpm, &st)) {
                shell->stats_cache_words = st.words;
                shell->stats_cache_chars = st.chars;
                shell->stats_cache_valid = 1;
                snprintf(shell->stats_label, sizeof shell->stats_label,
                         YAMD_T("words: %zu, chars: %zu"), st.words, st.chars);
                snprintf(shell->stats_lang_id, sizeof shell->stats_lang_id, "%s", lang);
            } else {
                shell->stats_label[0] = '\0';
                shell->stats_cache_valid = 0;
            }
            shell->stats_dirty = 0;
        }
        if (shell->stats_label[0])
            cui_status_bar_text_ex(ctx, shell->stats_label, NULL);
    }
    cui_status_bar_spacer(ctx);
    cui_status_bar_text_ex(ctx, "UTF-8", NULL);
    cui_status_bar_text_ex(ctx, doc->eol == YAMD_EOL_CRLF ? "CRLF" : doc->eol == YAMD_EOL_CR ? "CR" : "LF", NULL);
    if (frame->export_active) {
        /* A background export takes the saved-state slot: progress with a
         * clickable Cancel export item (docs/03 §3.9.11, FR-IO-002). */
        char label[128];
        cui_status_progress_opts po;
        cui_status_item_opts io;
        snprintf(label, sizeof label, YAMD_T("Exporting %s"),
                 frame->export_name && frame->export_name[0] ? frame->export_name : "");
        memset(&po, 0, sizeof po);
        po.label = label;
        po.width = 96.0f;
        cui_status_bar_progress_ex(ctx, (float)frame->export_progress / 100.0f, &po);
        memset(&io, 0, sizeof io);
        io.tooltip = YAMD_T("Cancel export");
        if (cui_status_bar_item_ex(ctx, YAMD_T("Cancel export"), &io)) shell->export_cancel_request = 1;
    } else if (frame->upload_active && frame->upload_total > 0) {
        /* A background upload takes the saved-state slot: progress with a
         * clickable Cancel item (docs/03 §3.4.3, FR-IMG-008). */
        char label[64];
        cui_status_progress_opts po;
        cui_status_item_opts io;
        snprintf(label, sizeof label, YAMD_T("Uploading %d/%d"), frame->upload_done,
                 frame->upload_total);
        memset(&po, 0, sizeof po);
        po.label = label;
        po.width = 72.0f;
        cui_status_bar_progress_ex(ctx,
                                   (float)frame->upload_done / (float)frame->upload_total,
                                   &po);
        memset(&io, 0, sizeof io);
        io.tooltip = YAMD_T("Cancel upload");
        if (cui_status_bar_item_ex(ctx, YAMD_T("Cancel"), &io)) shell->upload_cancel_request = 1;
    } else {
        cui_status_bar_text_ex(ctx, doc->modified ? YAMD_T("Unsaved") : YAMD_T("Saved"), NULL);
    }
    cui_status_bar_end(ctx);
}

/* The paint callback runs after layout, with this frame's final rectangle, so
 * the canvas is what records where the document was drawn. */
typedef struct yamd_canvas_paint_user {
    yamd_shell *shell;
    const yamd_doc *doc;
} yamd_canvas_paint_user;

/* Where the input method should put its candidate window: the caret of the
 * editing canvas, in window points. The caret is read after the paint has laid
 * the block out, so an edit that changed the layout is still measured on the
 * frame that paints it. Only the focused canvas asks: a dialog's text field
 * (which CUI positions itself) must not be overridden by a stale canvas caret. */
static void update_ime_rect(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc,
                            cui_rect rect) {
    float x, y, w = 2.0f, h;
    if (!shell->canvas_id) return;
    if (!cui_component_has_input(yamd_ui_ctx(ui), (cui_id)shell->canvas_id)) return;
    if (shell->render) {
        double gx = 0.0, gy = 0.0, gh = 0.0;
        if (yamd_doc_view_caret(&shell->view, doc->caret, &gx, &gy, &gh) != 0) return;
        x = rect.x + (float)gx;
        y = rect.y + (float)(gy - yamd_doc_view_scroll_y(&shell->view));
        h = (float)gh;
    } else {
        x = rect.x + shell->editor.caret_x;
        y = rect.y + shell->editor.caret_y;
        h = shell->editor.caret_h;
    }
    /* Keep the candidate window inside the canvas when the caret is scrolled
     * to an edge; the text it belongs to is still on screen there. */
    if (h > 0.0f && h <= rect.h) {
        if (y < rect.y) y = rect.y;
        if (y + h > rect.y + rect.h) y = rect.y + rect.h - h;
    }
    if (x < rect.x) x = rect.x;
    if (x > rect.x + rect.w) x = rect.x + rect.w;
    yamd_ui_set_text_input_rect(ui, x, y, w, h);
}

/* The document canvas owns its own virtual scroll offset, so CUI's scroll
 * container cannot host it. One geometry helper feeds both the thumb painted
 * in paint_document and the drag/track input handled in yamd_shell_build. */
#define SHELL_SB_ZONE 12.0f

typedef struct shell_sb_geom {
    int visible;
    float thumb_w, thumb_h;
    float track;
    float thumb_local_x, thumb_local_y; /* relative to canvas origin */
} shell_sb_geom;

static int shell_doc_scroll_metrics(const yamd_shell *shell, float view_h,
                                    double *total_h, double *scroll_y, double *max_y) {
    double t, y;
    if (shell->render) {
        t = yamd_doc_view_total_height(&shell->view);
        y = yamd_doc_view_scroll_y(&shell->view);
    } else {
        t = (double)shell->editor.total_height;
        y = (double)shell->editor.scroll_y;
    }
    if (view_h <= 0.0f || t - (double)view_h <= 0.5) return 0;
    *total_h = t;
    *max_y = t - (double)view_h;
    *scroll_y = y < 0.0 ? 0.0 : (y > *max_y ? *max_y : y);
    return 1;
}

static void shell_doc_sb_geom(const yamd_shell *shell, float view_w, float view_h, int big,
                              shell_sb_geom *g) {
    double t = 0.0, y = 0.0, max_y = 0.0;
    memset(g, 0, sizeof *g);
    if (!shell_doc_scroll_metrics(shell, view_h, &t, &y, &max_y)) return;
    g->visible = 1;
    g->thumb_h = (float)(view_h * view_h / t);
    if (g->thumb_h < 28.0f) g->thumb_h = 28.0f;
    if (g->thumb_h > view_h - 6.0f) g->thumb_h = view_h - 6.0f;
    if (g->thumb_h < 1.0f) g->thumb_h = 1.0f;
    g->track = view_h - g->thumb_h - 6.0f;
    g->thumb_local_y = 3.0f + (max_y > 0.0 ? (float)(y / max_y) : 0.0f) * g->track;
    g->thumb_w = big ? 8.0f : 6.0f;
    g->thumb_local_x = view_w - g->thumb_w - 3.0f;
}

static void shell_paint_doc_scrollbar(yamd_shell *shell, cui_ctx *ctx, cui_rect rect) {
    shell_sb_geom g;
    cui_vec2 mp = cui_mouse_pos(ctx);
    int hovered = (mp.x >= rect.x + rect.w - SHELL_SB_ZONE && mp.x <= rect.x + rect.w &&
                   mp.y >= rect.y && mp.y <= rect.y + rect.h);
    cui_rect th;
    shell_doc_sb_geom(shell, rect.w, rect.h, hovered || shell->scrollbar_drag, &g);
    if (!g.visible) return;
    th.x = rect.x + g.thumb_local_x;
    th.y = rect.y + g.thumb_local_y;
    th.w = g.thumb_w;
    th.h = g.thumb_h;
    /* Vector overlay drawn after the document image: crisp, and hovering or
     * dragging the thumb never invalidates the document's raster cache. */
    /* CUI_COLOR_* is a token-encoded literal (alpha byte 0), not a color: resolve
     * it with cui_color_of before scaling alpha, or draw_rect replaces the token
     * with a fully opaque theme fill. */
    cui_draw_rect(ctx, th, CUI_CORNERS(th.w * 0.5f),
                  cui_alpha(cui_color_of(ctx, CUI_COLOR_FOREGROUND),
                            (hovered || shell->scrollbar_drag) ? 0.42f : 0.28f));
}

static void paint_document(cui_ctx *ctx, cui_rect rect, void *user) {
    yamd_canvas_paint_user *p = (yamd_canvas_paint_user *)user;
    yamd_ui *ui;
    ui = yamd_ui_from_ctx(ctx);
    if (!ui) return;
    p->shell->canvas_x = rect.x;
    p->shell->canvas_y = rect.y;
    p->shell->canvas_w = rect.w;
    p->shell->canvas_h = rect.h;
    /* The wheel over this rectangle is the document's, not the page's. The
     * region is recorded from the paint callback because that is where the
     * layout has a final rectangle; CUI hit-tests it on the next frame, so a
     * popup over the canvas keeps the wheel (docs/03 §3.2). */
    cui_wheel_region(ctx, (cui_id)yamd_ui_wheel_id(ui), rect);
    /* Presentation mode covers the whole viewport with an opaque borderless
     * surface. Painting the hidden document underneath rasterizes and uploads
     * a full-window bitmap on every frame and stalls the switch for ~150 ms
     * when the window size changes. */
    if (p->shell->enlarge_open &&
        (p->shell->enlarge_present || p->shell->enlarge_doc_hold)) return;
    if (p->shell->render) {
        /* The rendered view paints its own pixels and hands them over as one
         * picture; the source view draws text runs through the widget layer. */
        (void)yamd_doc_view_paint(&p->shell->view, ui, rect.x, rect.y, rect.w, rect.h);
        update_ime_rect(p->shell, ui, p->doc, rect);
    } else {
        p->shell->editor.caret_visible = p->shell->caret_blink_on ? 1 : 0;
        p->shell->editor.preview = (p->shell->alt_drag_active && p->shell->alt_drag_valid)
                                       ? &p->shell->alt_drag_preview
                                       : NULL;
        yamd_editor_paint(&p->shell->editor, ui, p->doc, rect.x, rect.y, rect.w, rect.h);
        update_ime_rect(p->shell, ui, p->doc, rect);
    }
    shell_paint_doc_scrollbar(p->shell, ctx, rect);
}

/* Any modal that should keep the table hover toolbar and drag gestures quiet. */
static int shell_slash_popup_contains(const yamd_shell *shell, float wx, float wy) {
    return shell->slash_open && shell->slash_popup_w > 0.0f &&
           wx >= shell->slash_popup_x && wx <= shell->slash_popup_x + shell->slash_popup_w &&
           wy >= shell->slash_popup_y && wy <= shell->slash_popup_y + shell->slash_popup_h;
}

static int shell_table_modal(const yamd_shell *shell) {
    return shell->conflict_open || shell->close_prompt_open || shell->quick_open_open ||
           shell->palette_open ||
           shell->fs_prompt_open || shell->table_dialog_open || shell->table_count_dialog_open ||
           shell->upload_confirm_open || shell->external_confirm_open ||
           shell->link_confirm_open ||
           shell->image_ops_open ||
           shell->upload_settings_open || shell->upload_result_open ||
           shell->about_open || shell->update_open ||
           shell->preferences_open || shell->export_dialog_open ||
           shell->export_picker_open || shell->diagram_board_open || shell->enlarge_open ||
           shell->enlarge_png_picker_open;
}

int yamd_shell_modal_open(const yamd_shell *shell) {
    return shell ? shell_table_modal(shell) : 0;
}

/* Any of CUI's file/folder pickers is up. A picker is a modal over the window,
 * so global shortcuts must stay quiet while one is open: otherwise Ctrl+V
 * aimed at the picker's path or name field would also paste into the document
 * underneath (and save it corrupted), and Ctrl+B/Z would edit it unseen. */
static int shell_picker_open(const yamd_shell *shell) {
    return shell->cache_picker_open || shell->open_picker_open ||
           shell->save_as_picker_open || shell->export_picker_open ||
           shell->image_picker_open || shell->image_ops_folder_picker_open ||
           shell->spell_picker_open || shell->enlarge_png_picker_open;
}

/* ---- FR-WYS-024: Alt+drag multi-caret placement (plan D6) ---- */

int yamd_mc_drag_carets(const yamd_doc *doc, int line_a, int line_b, double ta, double tb,
                        yamd_mc_col_resolver resolve, void *user, yamd_caret_set *out) {
    int count, lo_line, hi_line, line, order = 0;
    const char *text;
    size_t len, n = 0;

    if (!doc || !resolve || !out) return 0;
    out->count = 0;
    count = yamd_doc_line_count(doc);
    if (count < 1) return 0;
    if (line_a < 1) line_a = 1;
    if (line_a > count) line_a = count;
    if (line_b < 1) line_b = 1;
    if (line_b > count) line_b = count;
    lo_line = line_a < line_b ? line_a : line_b;
    hi_line = line_a < line_b ? line_b : line_a;
    if ((size_t)(hi_line - lo_line + 1) > YAMD_MULTI_CARET_MAX) return 0;
    if (!yamd_caret_set_reserve(out, (size_t)(hi_line - lo_line + 1))) return 0;

    /* The moving end (line_b) is the primary cursor: slot 0, before the rest. */
    for (order = 0; order <= hi_line - lo_line; order++) {
        size_t a = 0, b = 0;
        if (order == 0) {
            line = line_b;
        } else {
            line = lo_line + (order - 1);
            if (line >= line_b) line++;
        }
        if (resolve(user, line, ta, &a) != 0 || resolve(user, line, tb, &b) != 0) {
            out->count = 0;
            return 0;
        }
        out->items[n].anchor = a;
        out->items[n].caret = b;
        n++;
    }
    out->count = n;
    text = yamd_doc_text(doc);
    len = doc->len;
    if (!yamd_caret_set_normalize(out, text, len, 1)) {
        out->count = 0;
        return 0;
    }
    return 1;
}

static int shell_mc_source_col(void *user, int line, double target, size_t *out) {
    const yamd_doc *doc = (const yamd_doc *)user;
    int col = (int)(target >= 0.0 ? target + 0.5 : target - 0.5);
    if (col < 1) col = 1;
    *out = yamd_editor_column_offset(doc, line, col);
    return 0;
}

static int shell_mc_render_col(void *user, int line, double target, size_t *out) {
    return yamd_doc_view_column_offset((const yamd_doc_view *)user, line, target, out) == 0 ? 0 : 1;
}

/* Recomputes the Alt+drag preview from the pointer's canvas-local position. */
static void shell_alt_drag_update(yamd_shell *shell, cui_ctx *ctx, const yamd_doc *doc, double mx,
                                  double my) {
    const char *text = yamd_doc_text(doc);
    size_t text_len = doc->len;
    size_t off = 0;
    int hit, cur_line = 1, cur_col = 1, count, status;
    int line_count = yamd_doc_line_count(doc);
    int press_line = shell->alt_drag_press_line;
    double ta, tb;

    if (line_count < 1) line_count = 1;
    if (press_line < 1) press_line = 1;
    if (press_line > line_count) press_line = line_count;
    shell->alt_drag_preview.count = 0;
    if (shell->render) {
        double scroll = yamd_doc_view_scroll_y(&shell->view);
        hit = yamd_doc_view_hit(&shell->view, mx, my + scroll, &off);
    } else {
        hit = yamd_editor_hit(&shell->editor, ctx, doc, (float)mx, (float)my, &off);
    }
    if (hit != 0) {
        shell->alt_drag_valid = 0;
        return;
    }
    yamd_doc_line_col(doc, off, &cur_line, &cur_col);
    if (cur_line < 1) cur_line = 1;
    if (cur_line > line_count) cur_line = line_count;
    if (shell->render) {
        ta = shell->alt_drag_press_x;
        tb = fabs(mx - ta) >= 6.0 ? mx : ta; /* one-glyph dead zone -> point cursors */
    } else {
        ta = shell->alt_drag_press_col;
        tb = (double)cur_col;
    }
    count = press_line < cur_line ? cur_line - press_line + 1 : press_line - cur_line + 1;
    if ((size_t)count > YAMD_MULTI_CARET_MAX) {
        shell->alt_drag_valid = 0;
        shell->caret_limit_pending = 1;
        return;
    }
    if (shell->render) {
        status = yamd_mc_drag_carets(doc, press_line, cur_line, ta, tb, shell_mc_render_col,
                                     &shell->view, &shell->alt_drag_preview);
    } else {
        status = yamd_mc_drag_carets(doc, press_line, cur_line, ta, tb, shell_mc_source_col,
                                     (void *)doc, &shell->alt_drag_preview);
    }
    shell->alt_drag_valid = status;
    (void)text;
    (void)text_len;
}

/* Runs one frame of the Alt+drag gesture. Returns 1 when the gesture owns the
 * mouse for this frame (the normal press/click/caret machine must not run). */
static int shell_alt_drag_frame(yamd_shell *shell, cui_ctx *ctx, const yamd_doc *doc, double mx,
                                double my, int pressed) {
    int mods = cui_key_mods(ctx);
    int alt = (mods & CUI_MOD_ALT) != 0 && (mods & CUI_MOD_CTRL) == 0;
    int down = cui_mouse_down(ctx, CUI_MOUSE_LEFT) ? 1 : 0;
    int in_canvas = shell->canvas_w > 0.0f && shell->canvas_h > 0.0f && mx >= 0.0 && my >= 0.0 &&
                    mx < (double)shell->canvas_w && my < (double)shell->canvas_h;
    int modal = shell_table_modal(shell) || shell_picker_open(shell);

    if (!doc) return 0;
    if (!shell->alt_drag_active) {
        size_t off = 0;
        int hit, line = 1, col = 1;
        if (!alt || !pressed || !in_canvas || modal) return 0;
        if (shell->render) {
            hit = yamd_doc_view_hit(&shell->view, mx,
                                    my + yamd_doc_view_scroll_y(&shell->view), &off);
        } else {
            hit = yamd_editor_hit(&shell->editor, ctx, doc, (float)mx, (float)my, &off);
        }
        if (hit != 0) return 0;
        shell->alt_drag_active = 1;
        shell->alt_drag_started = 1;
        shell->alt_drag_press_off = off;
        shell->alt_drag_press_x = mx;
        shell->alt_drag_press_y = my;
        yamd_doc_line_col(doc, off, &line, &col);
        shell->alt_drag_press_line = line;
        shell->alt_drag_press_col = (double)col;
        shell->alt_drag_valid = 0;
        shell->alt_drag_preview.count = 0;
        /* The press is this gesture's, not a click's. */
        shell->press_active = 0;
        shell->press_moved = 0;
        shell->have_click = 0;
        shell->click_pending = 0;
        shell->canvas_focus_pending = 1;
        shell_alt_drag_update(shell, ctx, doc, mx, my);
        return 1;
    }
    if (down) {
        shell_alt_drag_update(shell, ctx, doc, mx, my);
        return 1;
    }
    /* Release: hand the preview set to the app to apply after the frame. */
    yamd_caret_set_free(&shell->pending_cursors);
    yamd_caret_set_init(&shell->pending_cursors);
    if (shell->alt_drag_valid && shell->alt_drag_preview.count >= 1 &&
        yamd_caret_set_clone(&shell->pending_cursors, &shell->alt_drag_preview))
        shell->cursor_set_pending = 1;
    shell->alt_drag_active = 0;
    shell->alt_drag_started = 0;
    shell->alt_drag_valid = 0;
    shell->alt_drag_preview.count = 0;
    shell->press_active = 0;
    shell->press_moved = 0;
    shell->have_click = 0;
    shell->click_pending = 0;
    shell->canvas_focus_pending = 1;
    return 1;
}

static void shell_doc_set_scroll_y(yamd_shell *shell, double y) {
    if (shell->render) {
        (void)yamd_doc_view_scroll_to(&shell->view, y);
    } else {
        (void)yamd_editor_scroll_by(&shell->editor, y - (double)shell->editor.scroll_y);
    }
}

/* Right-edge scrollbar press/drag/track jump. Returns 1 while the pointer is on
 * the scrollbar gesture (including its release frame) so the caller's gesture
 * gate skips caret placement and text selection for that press. */
static int shell_doc_scrollbar_input(yamd_shell *shell, cui_ctx *ctx) {
    float cw = shell->canvas_w, ch = shell->canvas_h;
    cui_vec2 mp = cui_mouse_pos(ctx);
    float lx = mp.x - shell->canvas_x, ly = mp.y - shell->canvas_y;
    int ldown = cui_mouse_down(ctx, CUI_MOUSE_LEFT) ? 1 : 0;
    int lpress = ldown && !shell->scrollbar_prev_down;
    int active = shell->scrollbar_drag;
    double t = 0.0, y = 0.0, max_y = 0.0;
    shell_sb_geom g;

    shell->scrollbar_prev_down = ldown;
    if (ch <= 0.0f || cw <= 0.0f) {
        shell->scrollbar_drag = 0;
        return active;
    }

    if (!shell->scrollbar_drag && lpress && !shell_table_modal(shell) &&
        shell_doc_scroll_metrics(shell, ch, &t, &y, &max_y) &&
        lx >= cw - SHELL_SB_ZONE && lx <= cw && ly >= 0.0f && ly <= ch) {
        shell_doc_sb_geom(shell, cw, ch, 1, &g);
        if (ly >= g.thumb_local_y && ly <= g.thumb_local_y + g.thumb_h)
            shell->scrollbar_grab = ly - g.thumb_local_y;
        else
            shell->scrollbar_grab = g.thumb_h * 0.5f; /* track click: thumb jumps to pointer */
        shell->scrollbar_drag = 1;
        active = 1;
    }

    if (shell->scrollbar_drag) {
        active = 1;
        shell->press_active = 0;
        shell->press_moved = 0;
        shell->have_click = 0;
        if (ldown) {
            if (shell_doc_scroll_metrics(shell, ch, &t, &y, &max_y)) {
                double ny;
                shell_doc_sb_geom(shell, cw, ch, 1, &g);
                ny = (double)(ly - 3.0f - shell->scrollbar_grab) /
                     (g.track > 1.0f ? (double)g.track : 1.0) * max_y;
                shell_doc_set_scroll_y(shell, ny);
            }
        } else {
            shell->scrollbar_drag = 0;
        }
    }
    return active;
}

/* Sizes and gaps of the table hover controls (FR-TBL-003/004): the row head
 * is a vertical add/delete pair in the left gutter, the column head a
 * horizontal pair at the column's head, and the toolbar a single row above
 * (or below) the table. Each is a small floating card: surface fill, hairline
 * border, rounded corners and a soft shadow, holding ghost buttons so only
 * the icons and labels carry colour. */
#define TABLE_HEAD_BTN 20.0    /* square add/delete button, logical points */
#define TABLE_HEAD_PAD 1.0
#define TABLE_HEAD_GAP 2.0
#define TABLE_HEAD_OFFSET 2.0  /* card edge to the table edge */
#define TABLE_HEAD_SHORT (TABLE_HEAD_BTN + 2.0 * TABLE_HEAD_PAD)
#define TABLE_HEAD_LONG (2.0 * TABLE_HEAD_BTN + TABLE_HEAD_GAP + 2.0 * TABLE_HEAD_PAD)
#define TABLE_TOOLBAR_H 46.0   /* CUI compact grouped pill: 30pt buttons + group/pill pads */
#define TABLE_TOOLBAR_W 308.0  /* natural compact pill outer width: 298pt content + 2x5pt pad */
#define TABLE_TOOLBAR_OFFSET 4.0
#define TABLE_HOVER_BRIDGE 8.0 /* keeps the controls while crossing the gaps */

/* The bounding box of the hovered table and its visible controls. Any pointer
 * moving from the table onto a control travels only through this rectangle,
 * so the controls stay put across the gaps between the table and the cards
 * (and across the cards' inner padding) instead of vanishing before the
 * pointer arrives. Moving away from the table leaves the box and hides them
 * at once. */
static int table_hover_bridge(const yamd_shell *shell, double mx, double my) {
    double x0 = shell->table_hover_x, y0 = shell->table_hover_y;
    double x1 = x0 + shell->table_hover_w, y1 = y0 + shell->table_hover_h;
    if (shell->table_toolbar_shown) {
        if (shell->table_toolbar_x < x0) x0 = shell->table_toolbar_x;
        if (shell->table_toolbar_y < y0) y0 = shell->table_toolbar_y;
        if (shell->table_toolbar_x + shell->table_toolbar_w > x1)
            x1 = shell->table_toolbar_x + shell->table_toolbar_w;
        if (shell->table_toolbar_y + shell->table_toolbar_h > y1)
            y1 = shell->table_toolbar_y + shell->table_toolbar_h;
    }
    if (shell->table_toolbar_overflow_open && shell->table_toolbar_overflow_w > 0.0) {
        double ox0 = shell->table_toolbar_overflow_x;
        double oy0 = shell->table_toolbar_overflow_y;
        double ox1 = ox0 + shell->table_toolbar_overflow_w;
        double oy1 = oy0 + shell->table_toolbar_overflow_h;
        if (ox0 < x0) x0 = ox0;
        if (oy0 < y0) y0 = oy0;
        if (ox1 > x1) x1 = ox1;
        if (oy1 > y1) y1 = oy1;
    }
    if (shell->table_row_head_shown) {
        if (shell->table_row_head_x < x0) x0 = shell->table_row_head_x;
        if (shell->table_row_head_y < y0) y0 = shell->table_row_head_y;
        if (shell->table_row_head_x + shell->table_row_head_w > x1)
            x1 = shell->table_row_head_x + shell->table_row_head_w;
        if (shell->table_row_head_y + shell->table_row_head_h > y1)
            y1 = shell->table_row_head_y + shell->table_row_head_h;
    }
    if (shell->table_column_head_shown) {
        if (shell->table_column_head_x < x0) x0 = shell->table_column_head_x;
        if (shell->table_column_head_y < y0) y0 = shell->table_column_head_y;
        if (shell->table_column_head_x + shell->table_column_head_w > x1)
            x1 = shell->table_column_head_x + shell->table_column_head_w;
        if (shell->table_column_head_y + shell->table_column_head_h > y1)
            y1 = shell->table_column_head_y + shell->table_column_head_h;
    }
    return mx >= x0 - TABLE_HOVER_BRIDGE && mx <= x1 + TABLE_HOVER_BRIDGE &&
           my >= y0 - TABLE_HOVER_BRIDGE && my <= y1 + TABLE_HOVER_BRIDGE;
}

/* The hover rectangle and the bridge box are cached in window coordinates,
 * measured against the viewport of the frame that hit the cell. They describe
 * the same table only while the scroll offset, document, layout revision and
 * canvas rectangle are unchanged; once the view scrolls under a stationary
 * pointer the table moves away and the bridge must not hold the cards at the
 * old screen position over unrelated text. */
static int table_hover_view_same(const yamd_shell *shell) {
    const yamd_doc_view *v = &shell->view;
    return shell->table_hover_doc == v->doc &&
           shell->table_hover_scroll == yamd_doc_view_scroll_y(v) &&
           shell->table_hover_canvas_x == shell->canvas_x &&
           shell->table_hover_canvas_y == shell->canvas_y &&
           shell->table_hover_canvas_w == shell->canvas_w &&
           shell->table_hover_canvas_h == shell->canvas_h;
}

/* Re-reads the hovered table's rectangle from the current view. Returns 1
 * with the rectangle refreshed, 2 while the view is between an edit and its
 * next paint (the parse already knows the block, the lazy index is not built
 * yet, so the old rectangle is kept for that one frame), and 0 when the
 * remembered hover no longer describes a table: another block took its place
 * or its start moved. */
static int table_hover_refresh_rect(yamd_shell *shell) {
    const yamd_doc_view *v = &shell->view;
    size_t s = 0, e = 0;
    double l = 0.0, t = 0.0, w = 0.0, h = 0.0;
    if (shell->table_hover_block < 0 ||
        yamd_doc_view_block_range(v, shell->table_hover_block, &s, &e) != 0)
        return 0;
    if (s != shell->table_hover_start || e <= s) return 0;
    if (!v->lazy || !v->have_index) return 2;
    if (!yamd_doc_view_table_rect(v, shell->table_hover_block, &l, &t, &w, &h)) return 0;
    shell->table_hover_x = (double)shell->canvas_x + l;
    shell->table_hover_y = (double)shell->canvas_y + t;
    shell->table_hover_w = w;
    shell->table_hover_h = h;
    return 1;
}

/* Finds the rendered table under the pointer and remembers the table, the
 * data row and the column under it (FR-TBL-003/006). While the pointer is on
 * or on its way from the table to the toolbar / row and column head cards
 * (the bridge box above) the remembered table stays put so their buttons
 * still know their target cell; that bridge is only valid in the viewport it
 * was measured in. */
static void update_table_hover(yamd_shell *shell, const yamd_doc *doc, cui_ctx *ctx) {
    cui_vec2 mp = cui_mouse_pos(ctx);
    double lx, ly, doc_y, left, top, w, h;
    int bi, row, col;
    size_t bs = 0, be = 0;

    if (!shell->render || yamd_doc_readonly(doc) || shell_table_modal(shell)) {
        shell->table_hover_valid = 0;
        shell->table_hover_pending = 0;
        return;
    }
    /* A cell under the pointer always wins, so scrolling a table under the
     * pointer keeps updating the target row and column at the new offset.
     * Only when the pointer is off the cells does the bridge box keep the
     * last target while it travels over to the controls - and only while the
     * viewport still matches the one the box was measured in and the table
     * still stands where the stored block says. */
    if (shell->canvas_w > 0.0f && shell->canvas_h > 0.0f) {
        lx = (double)mp.x - (double)shell->canvas_x;
        ly = (double)mp.y - (double)shell->canvas_y;
        if (lx >= 0.0 && ly >= 0.0 && lx <= (double)shell->canvas_w &&
            ly <= (double)shell->canvas_h) {
            doc_y = ly + yamd_doc_view_scroll_y(&shell->view);
            if (yamd_doc_view_table_hit(&shell->view, lx, doc_y, &bi, &row, &col, &left, &top,
                                         &w, &h) &&
                yamd_doc_view_block_range(&shell->view, bi, &bs, &be) == 0) {
                shell->table_hover_valid = 1;
                shell->table_hover_block = bi;
                shell->table_hover_start = bs;
                shell->table_hover_row = row;
                shell->table_hover_col = col;
                shell->table_hover_x = (double)shell->canvas_x + left;
                shell->table_hover_y = (double)shell->canvas_y + top;
                shell->table_hover_w = w;
                shell->table_hover_h = h;
                shell->table_hover_scroll = yamd_doc_view_scroll_y(&shell->view);
                shell->table_hover_doc = shell->view.doc;
                shell->table_hover_canvas_x = shell->canvas_x;
                shell->table_hover_canvas_y = shell->canvas_y;
                shell->table_hover_canvas_w = shell->canvas_w;
                shell->table_hover_canvas_h = shell->canvas_h;
                shell->table_hover_pending = 0;
                return;
            }
        }
    }
    if (shell->table_hover_valid && table_hover_view_same(shell)) {
        int fresh = table_hover_refresh_rect(shell);
        if (fresh != 0 && table_hover_bridge(shell, (double)mp.x, (double)mp.y)) {
            shell->table_hover_pending = fresh == 2;
            return;
        }
    }
    shell->table_hover_valid = 0;
    shell->table_hover_pending = 0;
}

static void table_toolbar_request(yamd_shell *shell, yamd_table_op op, int a) {
    shell->table_op_pending = 1;
    shell->table_op = op;
    shell->table_op_start = shell->table_hover_start;
    shell->table_op_row = shell->table_hover_row;
    shell->table_op_col = shell->table_hover_col;
    shell->table_op_a = a;
    shell->table_op_b = 0;
}

/* Adding a row/column from a button (FR-TBL-004): a table that has already
 * reached 10 rows or 6 columns asks how many rows/columns to add in a small
 * dialog instead of adding one; smaller tables insert one immediately. */
static void table_add_request(yamd_shell *shell, const yamd_doc *doc, int kind) {
    int rows = 0, cols = 0, over = 0;
    if (doc && yamd_table_shape_at(doc, shell->table_hover_start, &rows, &cols)) {
        if (kind == 0) over = rows >= 10;
        else over = cols >= 6;
    }
    if (!over) {
        table_toolbar_request(shell, kind == 0 ? YAMD_TABLE_OP_ADD_ROW : YAMD_TABLE_OP_ADD_COL,
                              0);
        return;
    }
    shell->table_count_dialog_open = true;
    shell->table_count_focus = 1;
    shell->table_count_kind = kind;
    shell->table_count_value = 1;
    shell->table_count_start = shell->table_hover_start;
    shell->table_count_row = shell->table_hover_row;
    shell->table_count_col = shell->table_hover_col;
}

static void table_head_card(cui_box *box, const char *id, cui_dir dir) {
    memset(box, 0, sizeof *box);
    box->id = id;
    box->dir = dir;
    box->gap = (float)TABLE_HEAD_GAP;
    box->pad = (float)TABLE_HEAD_PAD;
    box->bg = CUI_COLOR_SURFACE;
    box->border = 1.0f;
    box->border_color = CUI_COLOR_BORDER;
    box->radius = 10.0f;
    box->elevation = CUI_ELEVATION_RESTING;
    box->width = CUI_FILL;
    box->height = CUI_FILL;
    box->align = CUI_ALIGN_CENTER;
}

static void table_head_button_opts(cui_button_opts *cb, const char *tooltip, int danger) {
    memset(cb, 0, sizeof *cb);
    cb->size = CUI_SIZE_SM;
    cb->width = CUI_PX(TABLE_HEAD_BTN);
    cb->height = CUI_PX(TABLE_HEAD_BTN);
    cb->variant = CUI_BUTTON_GHOST;
    cb->tooltip = tooltip;
    if (danger) cb->color = CUI_COLOR_DANGER;
}

/* Row/column head add/delete buttons (FR-TBL-004, docs/03 §3.9.3). While a
 * table cell is hovered a small vertical card of two square icon buttons sits
 * in the left page gutter beside the hovered row, and a horizontal card sits
 * above the hovered column's header cell (below the table when there is no
 * room above, with the toolbar moved to make room). Both use the same card:
 * a neutral surface with a red minus icon for delete rather than a solid
 * danger fill, and both buttons share one size so neither turns into a tall
 * capsule. They act on the hovered row/column; the toolbar's row/column
 * buttons stay available too. */
static void build_table_heads(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_overlay_opts oo;
    cui_box box;
    cui_button_opts cb;
    double l = 0.0, t = 0.0, w = 0.0, h = 0.0, x = 0.0, y = 0.0;
    int old_row_shown = shell->table_row_head_shown;
    int old_col_shown = shell->table_column_head_shown;
    double old_rx = shell->table_row_head_x, old_ry = shell->table_row_head_y;
    double old_rw = shell->table_row_head_w, old_rh = shell->table_row_head_h;
    double old_cx = shell->table_column_head_x, old_cy = shell->table_column_head_y;
    double old_cw = shell->table_column_head_w, old_ch = shell->table_column_head_h;
    int hold = shell->table_hover_pending;
    int have_row = 0, have_col = 0;
    double row_w = TABLE_HEAD_SHORT, row_h = TABLE_HEAD_LONG;
    double col_w = TABLE_HEAD_LONG, col_h = TABLE_HEAD_SHORT;
    cui_rect r1, r2;

    shell->table_row_head_shown = 0;
    shell->table_column_head_shown = 0;
    if (!shell->table_hover_valid || shell->table_resize_active || shell->table_drag_armed)
        return;

    /* Row card: vertical pair in the gutter left of the hovered row, centred
     * on the row's band. The gutter is a page margin, so the card may extend
     * a few points past a short single-line row without covering the table. */
    if (yamd_doc_view_table_cell_rect(&shell->view, shell->table_hover_block,
                                      shell->table_hover_row, 0, &l, &t, &w, &h)) {
        x = shell->table_hover_x - row_w - TABLE_HEAD_OFFSET;
        if (x < (double)shell->canvas_x + 2.0) x = (double)shell->canvas_x + 2.0;
        y = (double)shell->canvas_y + t + h * 0.5 - row_h * 0.5;
        if (y < (double)shell->canvas_y + 2.0) y = (double)shell->canvas_y + 2.0;
        if (y + row_h > (double)shell->canvas_y + (double)shell->canvas_h - 2.0)
            y = (double)shell->canvas_y + (double)shell->canvas_h - 2.0 - row_h;
        if (y < (double)shell->canvas_y + 2.0) y = (double)shell->canvas_y + 2.0;
        have_row = 1;
    } else if (hold && old_row_shown) {
        x = old_rx;
        y = old_ry;
        row_w = old_rw;
        row_h = old_rh;
        have_row = 1;
    }
    if (have_row) {
        memset(&oo, 0, sizeof oo);
        cui_overlay_begin(ctx, "table-row-head", (float)x, (float)y, (float)row_w,
                          (float)row_h, &oo);
        table_head_card(&box, "table-row-head-box", CUI_COLUMN);
        cui_box_begin(ctx, &box);
        cui_push_id(ctx, "table-row-head");
        table_head_button_opts(&cb, YAMD_T("Add row below"), 0);
        if (cui_icon_button_id_ex(ctx, "###row-add", CUI_ICON_PLUS, &cb))
            table_add_request(shell, doc, 0);
        table_head_button_opts(&cb, YAMD_T("Delete row"), 1);
        if (cui_icon_button_id_ex(ctx, "###row-delete", CUI_ICON_MINUS, &cb))
            table_toolbar_request(shell, YAMD_TABLE_OP_DELETE_ROW, 0);
        r1 = cui_get_rect(ctx, cui_make_id(ctx, "###row-add"));
        r2 = cui_get_rect(ctx, cui_make_id(ctx, "###row-delete"));
        cui_pop_id(ctx);
        cui_box_end(ctx);
        cui_overlay_end(ctx);
        shell->table_row_head_x = x;
        shell->table_row_head_y = y;
        shell->table_row_head_w = row_w;
        shell->table_row_head_h = row_h;
        shell->table_row_head_shown = r1.w > 0.0f && r2.w > 0.0f;
    }

    /* Column card: horizontal pair above the hovered column's head, or below
     * the table when there is no room above for both this card and the
     * toolbar. */
    if (yamd_doc_view_table_cell_rect(&shell->view, shell->table_hover_block, 0,
                                      shell->table_hover_col, &l, &t, &w, &h)) {
        x = (double)shell->canvas_x + l + w * 0.5 - col_w * 0.5;
        if (x < (double)shell->canvas_x + 2.0) x = (double)shell->canvas_x + 2.0;
        if (x + col_w > (double)shell->canvas_x + (double)shell->canvas_w - 2.0)
            x = (double)shell->canvas_x + (double)shell->canvas_w - 2.0 - col_w;
        if (x < (double)shell->canvas_x + 2.0) x = (double)shell->canvas_x + 2.0;
        if (shell->table_hover_y - col_h - TABLE_HEAD_OFFSET - TABLE_TOOLBAR_H -
                TABLE_TOOLBAR_OFFSET >=
            (double)shell->canvas_y + 2.0) {
            y = shell->table_hover_y - col_h - TABLE_HEAD_OFFSET;
        } else {
            y = shell->table_hover_y + shell->table_hover_h + TABLE_HEAD_OFFSET;
            if (y + col_h > (double)shell->canvas_y + (double)shell->canvas_h - 2.0)
                y = (double)shell->canvas_y + (double)shell->canvas_h - 2.0 - col_h;
            if (y < (double)shell->canvas_y + 2.0) y = (double)shell->canvas_y + 2.0;
        }
        have_col = 1;
    } else if (hold && old_col_shown) {
        x = old_cx;
        y = old_cy;
        col_w = old_cw;
        col_h = old_ch;
        have_col = 1;
    }
    if (have_col) {
        memset(&oo, 0, sizeof oo);
        cui_overlay_begin(ctx, "table-column-head", (float)x, (float)y, (float)col_w,
                          (float)col_h, &oo);
        table_head_card(&box, "table-column-head-box", CUI_ROW);
        cui_box_begin(ctx, &box);
        cui_push_id(ctx, "table-column-head");
        table_head_button_opts(&cb, YAMD_T("Add column right"), 0);
        if (cui_icon_button_id_ex(ctx, "###col-add", CUI_ICON_PLUS, &cb))
            table_add_request(shell, doc, 1);
        table_head_button_opts(&cb, YAMD_T("Delete column"), 1);
        if (cui_icon_button_id_ex(ctx, "###col-delete", CUI_ICON_MINUS, &cb))
            table_toolbar_request(shell, YAMD_TABLE_OP_DELETE_COL, 0);
        r1 = cui_get_rect(ctx, cui_make_id(ctx, "###col-add"));
        r2 = cui_get_rect(ctx, cui_make_id(ctx, "###col-delete"));
        cui_pop_id(ctx);
        cui_box_end(ctx);
        cui_overlay_end(ctx);
        shell->table_column_head_x = x;
        shell->table_column_head_y = y;
        shell->table_column_head_w = col_w;
        shell->table_column_head_h = col_h;
        shell->table_column_head_shown = r1.w > 0.0f && r2.w > 0.0f;
    }
}

/* The floating toolbar above a hovered table (FR-TBL-003, docs/03 §3.9.3):
 * left/center/right alignment for the hovered column, row and column
 * insertion/deletion for the hovered cell, and Delete table. The eight
 * actions are icon-only CUI grouped-toolbar buttons in four raised group wells
 * (alignment, row ops, column ops, delete table) inside one compact muted pill
 * (300x46pt, centred over the table). Every button has an explicit stable id
 * and a localized tooltip; Delete actions keep the danger colour. Narrow
 * canvases fold trailing items into CUI's overflow menu. */
static void find_btn_opt(cui_button_opts *cb, const char *tip) {
    memset(cb, 0, sizeof *cb);
    cb->size = CUI_SIZE_SM;
    cb->tooltip = tip;
}

/* Floating find/replace bar at the canvas's top-right corner (docs/03 §3.9.8).
 * Non-modal: canvas keys keep working while the bar is open, and Esc closes
 * the bar leaving the current match selected. All document mutations and
 * match-list rebuilds happen in the app after the frame. */
static void build_find_bar(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_overlay_opts oo;
    cui_box outer, row, optrow;
    cui_input_opts io;
    cui_button_opts cb;
    double w = 680.0, h, x, y;
    char count_text[64];
    bool v;
    int input_flags;
    int want_focus;

    if (!shell->find_open) {
        shell->find_bar_x = shell->find_bar_y = shell->find_bar_w = shell->find_bar_h = 0.0f;
        return;
    }
    if ((double)shell->canvas_w - 24.0 < w) w = (double)shell->canvas_w - 24.0;
    if (w < 340.0) w = 340.0;
    x = (double)shell->canvas_x + (double)shell->canvas_w - w - 14.0;
    if (x < (double)shell->canvas_x + 6.0) x = (double)shell->canvas_x + 6.0;
    y = (double)shell->canvas_y + 10.0;
    h = 8.0 * 2.0 + 30.0 + 6.0 + 26.0 + (shell->find_replace_mode ? 6.0 + 30.0 : 0.0);

    memset(&oo, 0, sizeof oo);
    cui_overlay_begin(ctx, "find-bar", (float)x, (float)y, (float)w, (float)h, &oo);
    memset(&outer, 0, sizeof outer);
    outer.id = "find-bar-card";
    outer.dir = CUI_COLUMN;
    outer.gap = 6.0f;
    outer.pad = 8.0f;
    outer.bg = CUI_COLOR_SURFACE;
    outer.border = 1.0f;
    outer.border_color = CUI_COLOR_BORDER;
    outer.radius = 10.0f;
    outer.elevation = CUI_ELEVATION_FLOATING;
    outer.width = CUI_FILL;
    outer.height = CUI_FILL;
    cui_box_begin(ctx, &outer);
    cui_push_id(ctx, "find-bar");

    want_focus = shell->find_focus_pending;
    if (want_focus) shell->find_focus_pending = 0;

    memset(&row, 0, sizeof row);
    row.id = "find-bar-row";
    row.dir = CUI_ROW;
    row.width = CUI_FILL;
    row.height = CUI_PX(30);
    row.gap = 4.0f;
    row.align = CUI_ALIGN_CENTER;
    cui_box_begin(ctx, &row);

    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    cb.selected = shell->find_replace_mode != 0;
    cb.tooltip = YAMD_T("Replace...");
    if (cui_button_ex(ctx, YAMD_T("Replace"), &cb))
        shell->find_replace_mode = !shell->find_replace_mode;

    memset(&io, 0, sizeof io);
    io.placeholder = YAMD_T("Find...");
    io.size = CUI_SIZE_SM;
    io.width = CUI_GROW(1);
    io.autofocus = want_focus != 0;
    input_flags = cui_input_ex(ctx, "find-query", shell->find_query,
                               sizeof shell->find_query, &io);
    if (want_focus) cui_focus_id(ctx, cui_make_id(ctx, "find-query"));
    if (input_flags & CUI_CHANGED) shell->find_count_dirty = 1;
    if (input_flags & CUI_SUBMITTED)
        shell->find_action = (cui_key_mods(ctx) & CUI_MOD_SHIFT)
                                 ? YAMD_FIND_ACT_PREV
                                 : YAMD_FIND_ACT_NEXT;
    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE)) {
        shell->find_open = false;
        shell->canvas_focus_pending = 1;
    }

    if (shell->find_match_count > 0 && shell->find_match_index >= 0)
        snprintf(count_text, sizeof count_text, "%d/%d", shell->find_match_index + 1,
                 shell->find_match_count);
    else
        snprintf(count_text, sizeof count_text, "0/%d", shell->find_match_count);
    cui_muted(ctx, count_text);

    find_btn_opt(&cb, YAMD_T("Find previous"));
    cb.disabled = shell->find_match_count <= 0;
    if (cui_button_ex(ctx, YAMD_T("Previous"), &cb)) {
        shell->find_action = YAMD_FIND_ACT_PREV;
        shell->find_focus_pending = 1;
    }
    find_btn_opt(&cb, YAMD_T("Find next"));
    cb.disabled = shell->find_match_count <= 0;
    if (cui_button_ex(ctx, YAMD_T("Next"), &cb)) {
        shell->find_action = YAMD_FIND_ACT_NEXT;
        shell->find_focus_pending = 1;
    }
    find_btn_opt(&cb, YAMD_T("Close"));
    if (cui_button_ex(ctx, YAMD_T("Close"), &cb)) {
        shell->find_open = false;
        shell->canvas_focus_pending = 1;
    }
    cui_box_end(ctx);

    memset(&optrow, 0, sizeof optrow);
    optrow.id = "find-bar-opts";
    optrow.dir = CUI_ROW;
    optrow.width = CUI_FILL;
    optrow.height = CUI_PX(26);
    optrow.gap = 12.0f;
    optrow.align = CUI_ALIGN_CENTER;
    cui_box_begin(ctx, &optrow);
    v = shell->find_case_sensitive != 0;
    if (cui_checkbox_ex(ctx, YAMD_T("Case sensitive"), &v, NULL)) {
        shell->find_case_sensitive = v ? 1 : 0;
        shell->find_count_dirty = 1;
    }
    v = shell->find_whole_word != 0;
    if (cui_checkbox_ex(ctx, YAMD_T("Whole word"), &v, NULL)) {
        shell->find_whole_word = v ? 1 : 0;
        shell->find_count_dirty = 1;
    }
    v = shell->find_regex != 0;
    if (cui_checkbox_ex(ctx, YAMD_T("Regex"), &v, NULL)) {
        shell->find_regex = v ? 1 : 0;
        shell->find_count_dirty = 1;
    }
    if (shell->find_regex_error) cui_muted(ctx, YAMD_T("Invalid regex"));
    cui_box_end(ctx);

    if (shell->find_replace_mode) {
        cui_box rrow;
        int rflags;
        memset(&rrow, 0, sizeof rrow);
        rrow.id = "find-bar-replace-row";
        rrow.dir = CUI_ROW;
        rrow.width = CUI_FILL;
        rrow.height = CUI_PX(30);
        rrow.gap = 6.0f;
        rrow.align = CUI_ALIGN_CENTER;
        cui_box_begin(ctx, &rrow);

        memset(&io, 0, sizeof io);
        io.placeholder = YAMD_T("Replace");
        io.size = CUI_SIZE_SM;
        io.width = CUI_GROW(1);
        rflags = cui_input_ex(ctx, "find-replace-input", shell->find_replacement,
                              sizeof shell->find_replacement, &io);
        if (rflags & CUI_SUBMITTED) shell->find_action = YAMD_FIND_ACT_REPLACE_ONE;

        memset(&cb, 0, sizeof cb);
        cb.size = CUI_SIZE_SM;
        cb.disabled = !shell->find_query[0] || shell->find_match_count <= 0;
        if (cui_button_ex(ctx, YAMD_T("Replace"), &cb)) {
            shell->find_action = YAMD_FIND_ACT_REPLACE_ONE;
            shell->find_focus_pending = 1;
        }
        cb.variant = CUI_BUTTON_PRIMARY;
        if (cui_button_ex(ctx, YAMD_T("Replace all"), &cb)) {
            shell->find_action = YAMD_FIND_ACT_REPLACE_ALL;
            shell->find_focus_pending = 1;
        }
        cui_box_end(ctx);
    }

    cui_pop_id(ctx);
    cui_box_end(ctx);
    cui_overlay_end(ctx);
    shell->find_bar_x = (float)x;
    shell->find_bar_y = (float)y;
    shell->find_bar_w = (float)w;
    shell->find_bar_h = (float)h;
}

static void build_table_toolbar(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc,
                                double vis_x, double vis_w) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_overlay_opts oo;
    cui_box box;
    double x, y, w, h, max_w;

    shell->table_toolbar_shown = 0;
    if (!shell->table_hover_valid || shell->table_resize_active || shell->table_drag_armed)
        return;
    if (vis_w <= 0.0) return;
    max_w = vis_w - 4.0;
    if (max_w < 200.0) max_w = 200.0;
    /* Sidebar split min_second is 320 and narrow windows can be partly covered
     * by the overlay sidebar, so the visible canvas can be ~320pt wide; without
     * extra side margin the fold threshold (~310pt offered width) would never
     * be reached. Reserve 24pt per side on narrow visible canvases (monotonic
     * w = vis_w - 48, floored at 200 and capped at pill natural width + 16):
     * below ~358pt trailing groups fold into More instead of crowding edges.
     * Center on the visible canvas rather than table_hover_x/w because wide
     * tables scroll horizontally or extend beneath the overlay sidebar. */
    w = vis_w - 48.0;
    if (w < 200.0) w = 200.0;
    if (w > TABLE_TOOLBAR_W + 16.0) w = TABLE_TOOLBAR_W + 16.0;
    if (w > max_w) w = max_w;
    x = vis_x + (vis_w - w) * 0.5;
    if (x < vis_x + 2.0) x = vis_x + 2.0;
    if (x + w > vis_x + vis_w - 2.0) x = vis_x + vis_w - 2.0 - w;
    if (x < vis_x + 2.0) x = vis_x + 2.0;
    h = TABLE_TOOLBAR_H;
    /* Above the table when there is room; otherwise just below it, so the
     * toolbar never covers the header row's drag strip or a right click on
     * the first rows. When the column head card is shown above the table the
     * toolbar stacks above that card; below the table it follows the card. */
    if (shell->table_column_head_shown && shell->table_column_head_y < shell->table_hover_y) {
        y = shell->table_column_head_y - h - TABLE_TOOLBAR_OFFSET;
        if (y < (double)shell->canvas_y + 2.0)
            y = shell->table_hover_y + shell->table_hover_h + TABLE_TOOLBAR_OFFSET;
    } else {
        y = shell->table_hover_y - h - TABLE_TOOLBAR_OFFSET;
        if (y < (double)shell->canvas_y + 2.0) {
            y = shell->table_hover_y + shell->table_hover_h + TABLE_TOOLBAR_OFFSET;
            if (shell->table_column_head_shown)
                y = shell->table_column_head_y + shell->table_column_head_h + TABLE_TOOLBAR_OFFSET;
        }
    }
    if (y + h > (double)shell->canvas_y + (double)shell->canvas_h - 2.0)
        y = (double)shell->canvas_y + (double)shell->canvas_h - h - 2.0;
    if (y < (double)shell->canvas_y + 2.0) y = (double)shell->canvas_y + 2.0;

    shell->table_toolbar_overflow_open = 0;
    memset(&oo, 0, sizeof oo);
    oo.transparent = true; /* only the pill's buttons catch the pointer */
    cui_overlay_begin(ctx, "table-toolbar", (float)x, (float)y, (float)w, (float)h, &oo);
    memset(&box, 0, sizeof box);
    box.id = "table-toolbar-center";
    box.dir = CUI_ROW;
    box.width = CUI_FILL;
    box.height = CUI_FILL;
    box.align = CUI_ALIGN_CENTER;
    box.justify = CUI_JUSTIFY_CENTER;
    cui_box_begin(ctx, &box);
    {
        int col_align = doc ? yamd_table_col_align(doc, shell->table_hover_start,
                                                   shell->table_hover_col) : -1;
        /* Toggle values mirror the delimiter state for rendering only; the
         * document is updated from the returned click, never from *toggle. */
        bool al_l = col_align == 1, al_c = col_align == 2, al_r = col_align == 3;
        cui_toolbar(ctx, "table-toolbar-bar", .style = CUI_TOOLBAR_GROUPED, .compact = true) {
            cui_toolbar_group(ctx) {
                if (cui_toolbar_button(ctx, CUI_ICON_ALIGN_LEFT,
                                       .tooltip = YAMD_T("Align column left"),
                                       .toggle = &al_l, .id = "Left"))
                    table_toolbar_request(shell, YAMD_TABLE_OP_ALIGN_LEFT, 1);
                if (cui_toolbar_button(ctx, CUI_ICON_ALIGN_CENTER,
                                       .tooltip = YAMD_T("Align column center"),
                                       .toggle = &al_c, .id = "Center"))
                    table_toolbar_request(shell, YAMD_TABLE_OP_ALIGN_CENTER, 2);
                if (cui_toolbar_button(ctx, CUI_ICON_ALIGN_RIGHT,
                                       .tooltip = YAMD_T("Align column right"),
                                       .toggle = &al_r, .id = "Right"))
                    table_toolbar_request(shell, YAMD_TABLE_OP_ALIGN_RIGHT, 3);
            }
            cui_toolbar_group(ctx) {
                if (cui_toolbar_button(ctx, CUI_ICON_ROWS_2_PLUS_BOTTOM,
                                       .tooltip = YAMD_T("Add row below"), .id = "Add row"))
                    table_add_request(shell, doc, 0);
                if (cui_toolbar_button(ctx, CUI_ICON_MINUS,
                                       .tooltip = YAMD_T("Delete row"),
                                       .tone = CUI_TONE_DANGER, .id = "Delete row"))
                    table_toolbar_request(shell, YAMD_TABLE_OP_DELETE_ROW, 0);
            }
            cui_toolbar_group(ctx) {
                if (cui_toolbar_button(ctx, CUI_ICON_COLUMNS_2_PLUS_RIGHT,
                                       .tooltip = YAMD_T("Add column right"), .id = "Add column"))
                    table_add_request(shell, doc, 1);
                if (cui_toolbar_button(ctx, CUI_ICON_MINUS,
                                       .tooltip = YAMD_T("Delete column"),
                                       .tone = CUI_TONE_DANGER, .id = "Delete column"))
                    table_toolbar_request(shell, YAMD_TABLE_OP_DELETE_COL, 0);
            }
            cui_toolbar_group(ctx) {
                if (cui_toolbar_button(ctx, CUI_ICON_TRASH_2,
                                       .tooltip = YAMD_T("Delete table"),
                                       .tone = CUI_TONE_DANGER, .id = "Delete table"))
                    table_toolbar_request(shell, YAMD_TABLE_OP_DELETE_TABLE, 0);
            }
        }
    }
    cui_box_end(ctx);
    cui_overlay_end(ctx);
    {
        double bw = w >= TABLE_TOOLBAR_W + 16.0 ? TABLE_TOOLBAR_W : w;
        shell->table_toolbar_x = x + (w - bw) * 0.5;
        shell->table_toolbar_w = bw;
    }
    shell->table_toolbar_y = y;
    shell->table_toolbar_h = h;
    shell->table_toolbar_shown = 1;
    {
        /* `cui_toolbar_end` places the overflow popup at pid = b->id ^ 0x0F10Fu.
         * Its laid-out rect comes from the frame just ended; only trust it
         * while the popup node was actually built in the current frame. */
        cui_id bar_id, pid;
        cui_rect pr;
        bar_id = cui_make_id(ctx, "table-toolbar-bar");
        pid = bar_id ^ (cui_id)0x0F10Fu;
        pr = cui_get_rect(ctx, pid);
        if (cui_widget_built(ctx, pid) && pr.w > 0.0f && pr.h > 0.0f) {
            shell->table_toolbar_overflow_x = pr.x;
            shell->table_toolbar_overflow_y = pr.y;
            shell->table_toolbar_overflow_w = pr.w;
            shell->table_toolbar_overflow_h = pr.h;
            shell->table_toolbar_overflow_hold = 30; /* ~0.5s bridge after menu closes */
        }
        if (shell->table_toolbar_overflow_hold > 0 && shell->table_toolbar_overflow_w > 0.0) {
            shell->table_toolbar_overflow_hold--;
            shell->table_toolbar_overflow_open = 1;
        }
    }
}

/* The known language names (canonical names and aliases) whose ASCII
 * case-insensitive spelling starts with `typed`, excluding an exact match.
 * `typed` is trimmed first; an empty token yields nothing. */
static int code_suggestions_for(const char *typed, char out[][64], int max) {
    char trimmed[64];
    size_t a = 0, b, k;
    int total, i, n = 0;
    if (!typed || !out || max <= 0) return 0;
    b = strlen(typed);
    while (a < b && (typed[a] == ' ' || typed[a] == '\t')) a++;
    while (b > a && (typed[b - 1] == ' ' || typed[b - 1] == '\t')) b--;
    if (b == a || b - a >= sizeof trimmed) return 0;
    memcpy(trimmed, typed + a, b - a);
    trimmed[b - a] = '\0';
    total = yamd_syntax_alias_count();
    for (i = 0; i < total && n < max; i++) {
        char name[64];
        int len, match = 1;
        if (!yamd_syntax_alias(i, name, sizeof name)) continue;
        len = (int)strlen(name);
        if (len < (int)(b - a)) continue;
        for (k = 0; k < b - a; k++) {
            unsigned char x = (unsigned char)name[k], y = (unsigned char)trimmed[k];
            if (x >= 'A' && x <= 'Z') x = (unsigned char)(x - 'A' + 'a');
            if (y >= 'A' && y <= 'Z') y = (unsigned char)(y - 'A' + 'a');
            if (x != y) {
                match = 0;
                break;
            }
        }
        if (!match || len == (int)(b - a)) continue;
        snprintf(out[n], 64, "%s", name);
        n++;
    }
    return n;
}

/* Code block controls (FR-CODE-001/005, docs/03 §3.9.5): a language field at
 * the top-left of the hovered/active top-level fenced code block and a Copy
 * button. The field is expanded while the caret is inside the block; when the
 * pointer only hovers a non-empty block it collapses to a language label and
 * clicking that label puts the caret into the block so the field expands. */
static void build_code_controls(yamd_shell *shell, yamd_ui *ui,
                                const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_vec2 mp = cui_mouse_pos(ctx);
    cui_overlay_opts oo;
    cui_box box;
    const yamd_md_node *node;
    const char *src_lang, *lit;
    size_t lit_len = 0, bs = 0, be = 0;
    int active = -1, hover = -1, target = -1, ro = 0;
    int old_shown = shell->code_ctrl_shown, old_block = shell->code_ctrl_block;
    double old_x = shell->code_ctrl_x, old_y = shell->code_ctrl_y;
    double old_w = shell->code_ctrl_w, old_h = shell->code_ctrl_h;
    int old_suggest = shell->code_suggest_shown, keep_suggest = 0;
    double old_sx = shell->code_suggest_x, old_sy = shell->code_suggest_y;
    double old_sw = shell->code_suggest_w, old_sh = shell->code_suggest_h;
    double al = 0.0, at = 0.0, ah = 0.0;
    double hl = 0.0, ht = 0.0, hh = 0.0;
    double gl, gt, gh, gw = 0.0, bx, by, cw, ch = 32.0;
    int editing, empty, show_input, flags = 0;
    size_t lang_len;

    shell->code_ui_visible = 0;
    shell->code_ui_block = -1;
    shell->code_ui_editing = 0;
    shell->code_ui_readonly = 0;
    shell->code_suggest_shown = 0;
    shell->code_suggest_count = 0;
    shell->code_suggest_x = shell->code_suggest_y = 0.0;
    shell->code_suggest_w = shell->code_suggest_h = 0.0;
    shell->code_ctrl_shown = 0;
    /* This frame's paint has already run with last frame's value; clearing here
     * makes the next paint show the static header again unless we claim it
     * below. The header chrome lives in the code block card itself now, so the
     * controls overlay sits inside the card's 40pt header strip rather than
     * floating above the block. */
    shell->view.code_chrome_block = -1;
    if (old_suggest && (double)mp.x >= old_sx && (double)mp.x <= old_sx + old_sw &&
        (double)mp.y >= old_sy && (double)mp.y <= old_sy + old_sh)
        keep_suggest = 1;
    if (!shell->render || !frame->doc || shell->canvas_w <= 0.0f || shell->canvas_h <= 0.0f) return;
    if (shell_table_modal(shell) || shell->image_picker_open ||
        shell->image_ops_folder_picker_open)
        return;

    if (yamd_doc_view_block_at(&shell->view, frame->doc->caret) >= 0) {
        int bi = yamd_doc_view_block_at(&shell->view, frame->doc->caret);
        size_t cbs = 0, cbe = 0;
        /* The caret after a trailing code card is already on the normal
         * paragraph below it, not inside the block, even though block_at
         * clamps a document-end offset to the last block. */
        if (yamd_doc_view_block_range(&shell->view, bi, &cbs, &cbe) == 0 &&
            (frame->doc->caret < cbs || frame->doc->caret >= cbe))
            bi = -1;
        if (bi >= 0 && yamd_doc_view_code_block_box(&shell->view, bi, &al, &at, &gw, &ah)) {
            active = bi;
        } else if (old_shown && old_block == bi) {
            /* The edit that just landed dropped the height index and the next
             * paint rebuilds it after this build: keep the block active with
             * last frame's geometry so the controls stay put. */
            size_t rs = 0, re = 0;
            if (yamd_doc_view_block_range(&shell->view, bi, &rs, &re) == 0 &&
                frame->doc->caret >= rs && frame->doc->caret <= re) {
                active = bi;
                al = shell->code_block_left;
                at = shell->code_block_top;
                ah = shell->code_block_height;
                gw = shell->code_block_width;
            }
        }
    }
    /* While the pointer is on last frame's controls, keep their block even if
     * the controls extend past the block's right edge. */
    if (old_shown && old_block >= 0 && (double)mp.x >= old_x && (double)mp.x <= old_x + old_w &&
        (double)mp.y >= old_y && (double)mp.y <= old_y + old_h) {
        if (yamd_doc_view_code_block_box(&shell->view, old_block, &hl, &ht, &gw, &hh))
            hover = old_block;
    } else {
        double lx = (double)mp.x - (double)shell->canvas_x;
        double ly = (double)mp.y - (double)shell->canvas_y;
        if (lx >= 0.0 && ly >= 0.0 && lx <= (double)shell->canvas_w &&
            ly <= (double)shell->canvas_h) {
            int hb = -1;
            double doc_y = ly + yamd_doc_view_scroll_y(&shell->view);
            if (yamd_doc_view_code_block_at(&shell->view, lx, doc_y, &hb, &hl, &ht, &gw, &hh))
                hover = hb;
        }
    }
    target = active >= 0 ? active : hover;
    if (target < 0) return;
    if (target != old_block) shell->code_suggest_suppress = 0;
    if (target == active) {
        gl = al;
        gt = at;
        gh = ah;
    } else {
        gl = hl;
        gt = ht;
        gh = hh;
    }
    if (!(gw > 0.0)) gw = (double)shell->canvas_w - 2.0 * 24.0;
    node = yamd_md_block_at(shell->view.md, target, &bs, &be);
    if (!node || node->type != YAMD_MD_CODE_BLOCK || !node->fenced) return;
    (void)be;

    ro = yamd_doc_readonly(frame->doc);
    editing = target == active;
    empty = node->literal_len == 0;
    show_input = editing || empty;
    src_lang = node->info ? node->info : "";
    lit = node->literal ? node->literal : "";
    lit_len = node->literal_len;

    /* Code controls live in the card's header strip (inside the 40pt row the
     * renderer draws). The renderer leaves the static language label and copy
     * glyph out for this block next frame; the header's code glyph is replaced
     * by the icon below (or the input's own leading icon), so only one layer of
     * header content is ever visible. */
    {
        double header_y = (double)shell->canvas_y + gt - yamd_doc_view_scroll_y(&shell->view);
        double canvas_bottom = (double)shell->canvas_y + (double)shell->canvas_h;
        double canvas_right = (double)shell->canvas_x + (double)shell->canvas_w;
        if (header_y + YAMD_CODE_HEADER_HEIGHT <= (double)shell->canvas_y + 2.0 ||
            header_y >= canvas_bottom - 3.0)
            return;
        ch = YAMD_CODE_HEADER_HEIGHT - 8.0;
        cw = gw - 16.0;
        bx = (double)shell->canvas_x + gl + 8.0;
        by = header_y + 4.0;
        if (bx + cw > canvas_right - 6.0) cw = canvas_right - 6.0 - bx;
        if (cw < 96.0) cw = 96.0;
        if (by < (double)shell->canvas_y + 2.0) by = (double)shell->canvas_y + 2.0;
        if (by + ch > canvas_bottom - 2.0) by = canvas_bottom - 2.0 - ch;
    }

    memset(&oo, 0, sizeof oo);
    cui_overlay_begin(ctx, "code-controls", (float)bx, (float)by, (float)cw, (float)ch, &oo);
    cui_push_id(ctx, "code-controls");
    memset(&box, 0, sizeof box);
    box.id = "code-controls-box";
    box.dir = CUI_ROW;
    box.gap = 6.0f;
    box.pad = 0.0f;
    box.bg = (cui_color){0, 0, 0, 0};
    box.width = CUI_FILL;
    box.height = CUI_FILL;
    box.align = CUI_ALIGN_CENTER;
    cui_box_begin(ctx, &box);
    if (show_input) {
        cui_input_opts io;
        if (shell->code_lang_focus_pending) {
            shell->code_lang_focus_pending = 0;
            cui_focus_id(ctx, cui_make_id(ctx, "code-language-input"));
        }
        lang_len = node->info_len < sizeof shell->code_ui_lang - 1
                       ? node->info_len
                       : sizeof shell->code_ui_lang - 1;
        memcpy(shell->code_ui_lang, src_lang, lang_len);
        shell->code_ui_lang[lang_len] = '\0';
        memset(&io, 0, sizeof io);
        io.icon = CUI_ICON_CODE;
        io.placeholder = YAMD_T("Language");
        io.size = CUI_SIZE_SM;
        io.width = CUI_PX(cw - 48.0 < 240.0 ? cw - 48.0 : 240.0);
        io.disabled = ro != 0;
        flags = cui_input_ex(ctx, "code-language-input", shell->code_ui_lang,
                             sizeof shell->code_ui_lang, &io);
        if ((flags & (CUI_CHANGED | CUI_SUBMITTED)) && !ro) {
            shell->code_lang_pending = 1;
            shell->code_lang_pending_block = target;
            snprintf(shell->code_lang_pending_value, sizeof shell->code_lang_pending_value,
                     "%s", shell->code_ui_lang);
        }
        cui_spacer(ctx);
    } else {
        char label[160], shown[128];
        cui_button_opts cb;
        lang_len = node->info_len < sizeof shown - 1 ? node->info_len : sizeof shown - 1;
        memcpy(shown, src_lang, lang_len);
        shown[lang_len] = '\0';
        cui_icon(ctx, CUI_ICON_CODE, 14.0f, CUI_COLOR_TEXT_MUTED);
        snprintf(label, sizeof label, "%s###code-language-label", shown[0] ? shown : "text");
        memset(&cb, 0, sizeof cb);
        cb.size = CUI_SIZE_SM;
        cb.variant = CUI_BUTTON_GHOST;
        cb.tooltip = YAMD_T("Edit code language");
        if (cui_button_ex(ctx, label, &cb)) {
            shell->code_focus_pending = 1;
            /* The literal start, not the block start: the block start is the
             * opening fence, which draws the caret on the card's top edge
             * outside the code body. */
            shell->code_focus_offset = node->content_start;
            shell->code_lang_focus_pending = 1;
        }
        cui_spacer(ctx);
    }
    {
        cui_button_opts cb;
        memset(&cb, 0, sizeof cb);
        cb.size = CUI_SIZE_SM;
        cb.variant = CUI_BUTTON_GHOST;
        cb.tooltip = YAMD_T("View Enlarged");
        shell->enlarge_code_btn_shown = 0;
        if (cui_icon_button_id_ex(ctx, "Enlarge", CUI_ICON_MAXIMIZE_2, &cb)) {
            yamd_shell_enlarge_open(shell, YAMD_ENLARGE_CODE, target, 0, 0);
            shell->press_active = 0;
            shell->press_moved = 0;
            shell->click_pending = 0;
        }
        {
            cui_rect er = cui_get_rect(ctx, cui_make_id(ctx, "Enlarge"));
            if (er.w > 0.0f && er.h > 0.0f) {
                shell->enlarge_code_btn_shown = 1;
                shell->enlarge_code_btn_rect[0] = er.x;
                shell->enlarge_code_btn_rect[1] = er.y;
                shell->enlarge_code_btn_rect[2] = er.w;
                shell->enlarge_code_btn_rect[3] = er.h;
            }
        }
    }
    {
        cui_button_opts cb;
        int copied = shell->code_copy_at > 0.0 && cui_time(ctx) - shell->code_copy_at < 1.2;
        memset(&cb, 0, sizeof cb);
        cb.size = CUI_SIZE_SM;
        cb.variant = CUI_BUTTON_GHOST;
        cb.tooltip = YAMD_T("Copy code");
        if (cui_icon_button_id_ex(ctx, "Copy", copied ? CUI_ICON_CHECK : CUI_ICON_COPY, &cb)) {
            char *copy = (char *)malloc(lit_len + 1);
            if (copy) {
                memcpy(copy, lit, lit_len);
                copy[lit_len] = '\0';
                yamd_ui_clipboard_set(ui, copy);
                free(copy);
                shell->code_copy_pending = 1;
                shell->code_copy_at = cui_time(ctx);
            }
        }
    }
    cui_box_end(ctx);
    cui_pop_id(ctx);
    cui_overlay_end(ctx);
    shell->view.code_chrome_block = target;

    {
        char sug[8][64];
        int sn = 0, kb = cui_wants_keyboard(ctx) ? 1 : 0;
        if (kb && !shell->code_suggest_had_kb) shell->code_suggest_suppress = 0;
        shell->code_suggest_had_kb = kb;
        if (show_input && !ro && !shell->code_suggest_suppress && (kb || keep_suggest))
            sn = code_suggestions_for(shell->code_ui_lang, sug, 8);
        if (sn > 0) {
            double sx, sy, sw, sh, rh = 26.0, gap = 1.0, pad = 3.0;
            double block_top = (double)shell->canvas_y + gt -
                               yamd_doc_view_scroll_y(&shell->view);
            int si;
            sw = cw < 238.0 ? cw : 238.0;
            sx = bx;
            sh = (double)sn * (rh + gap) + pad * 2.0 - gap;
            /* Prefer opening above the whole card so the list never hides the
             * code; only when there is no room above the header does it drop
             * below the field. */
            if (block_top - 2.0 - sh >= (double)shell->canvas_y + 2.0)
                sy = block_top - 2.0 - sh;
            else
                sy = by + ch + 2.0;
            if (sy + sh > (double)shell->canvas_y + (double)shell->canvas_h - 2.0)
                sy = (double)shell->canvas_y + (double)shell->canvas_h - 2.0 - sh;
            if (sy < (double)shell->canvas_y + 2.0) sy = (double)shell->canvas_y + 2.0;
            memset(&oo, 0, sizeof oo);
            cui_overlay_begin(ctx, "code-suggestions", (float)sx, (float)sy, (float)sw,
                              (float)sh, &oo);
            cui_push_id(ctx, "code-suggestions");
            memset(&box, 0, sizeof box);
            box.id = "code-suggestions-box";
            box.dir = CUI_COLUMN;
            box.gap = 1.0f;
            box.pad = 3.0f;
            box.bg = CUI_COLOR_SURFACE;
            box.border = 1.0f;
            box.border_color = CUI_COLOR_BORDER_STRONG;
            box.radius = 10.0f;
            box.elevation = CUI_ELEVATION_RAISED;
            box.width = CUI_FILL;
            box.height = CUI_FILL;
            cui_box_begin(ctx, &box);
            for (si = 0; si < sn; si++) {
                char label[160];
                cui_button_opts cb;
                snprintf(label, sizeof label, "%.60s###code-suggest-%.80s", sug[si], sug[si]);
                memset(&cb, 0, sizeof cb);
                cb.size = CUI_SIZE_SM;
                cb.variant = CUI_BUTTON_GHOST;
                cb.full_width = true;
                cb.align_start = true;
                cb.height = CUI_PX(rh);
                cb.tooltip = YAMD_T("Use this language");
                if (cui_button_ex(ctx, label, &cb)) {
                    shell->code_lang_pending = 1;
                    shell->code_lang_pending_block = target;
                    do { char *dst_p = shell->code_lang_pending_value;
                         size_t mn = strlen(sug[si]);
                         if (mn >= sizeof shell->code_lang_pending_value)
                             mn = sizeof shell->code_lang_pending_value - 1;
                         memcpy(dst_p, sug[si], mn);
                         dst_p[mn] = '\0'; } while (0);
                    shell->code_suggest_suppress = 1;
                }
            }
            cui_box_end(ctx);
            cui_pop_id(ctx);
            cui_overlay_end(ctx);
            shell->code_suggest_shown = 1;
            shell->code_suggest_count = sn;
            shell->code_suggest_x = sx;
            shell->code_suggest_y = sy;
            shell->code_suggest_w = sw;
            shell->code_suggest_h = sh;
        }
    }

    shell->code_ui_visible = 1;
    shell->code_ui_block = target;
    shell->code_ui_editing = show_input ? 1 : 0;
    shell->code_ui_readonly = ro ? 1 : 0;
    shell->code_ctrl_shown = 1;
    shell->code_ctrl_block = target;
    shell->code_ctrl_x = bx;
    shell->code_ctrl_y = by;
    shell->code_ctrl_w = cw;
    shell->code_ctrl_h = ch + (shell->code_suggest_shown
                                   ? shell->code_suggest_h + 2.0
                                   : 0.0);
    shell->code_block_left = gl;
    shell->code_block_top = gt;
    shell->code_block_height = gh;
    shell->code_block_width = gw;
}

static void shell_enlarge_free_texture(yamd_shell *shell) {
    if (shell->enlarge_tex != YAMD_UI_IMAGE_NONE && shell->enlarge_tex_ui) {
        yamd_ui_image_destroy(shell->enlarge_tex_ui, shell->enlarge_tex);
    }
    shell->enlarge_tex = YAMD_UI_IMAGE_NONE;
    shell->enlarge_tex_ui = NULL;
    shell->enlarge_tex_w = shell->enlarge_tex_h = 0;
    shell->enlarge_img_w = shell->enlarge_img_h = 0;
    free(shell->enlarge_base_rgba);
    shell->enlarge_base_rgba = NULL;
    shell->enlarge_base_w = shell->enlarge_base_h = 0;
}

static void shell_enlarge_text_clear(yamd_shell *shell) {
    shell->enlarge_text_editing = false;
    shell->enlarge_text_input_focused = false;
    shell->enlarge_text_focus_request = false;
    shell->enlarge_text_buf[0] = '\0';
    shell->enlarge_text_box_screen[0] = shell->enlarge_text_box_screen[1] = 0.0f;
    shell->enlarge_text_box_screen[2] = shell->enlarge_text_box_screen[3] = 0.0f;
    shell->enlarge_text_submit_pending = false;
}

static void shell_enlarge_draft_reset(yamd_shell *shell) {
    if (shell->enlarge_erasing && shell->enlarge_an) {
        yamd_an_doc_end_batch(shell->enlarge_an);
    }
    shell->enlarge_drafting = false;
    shell->enlarge_draft_n = 0;
    shell->enlarge_moving_item = false;
    shell->enlarge_move_total_dx = shell->enlarge_move_total_dy = 0.0f;
    shell->enlarge_erasing = false;
    shell->enlarge_manual_pan = false;
}


static void shell_enlarge_apply_sw_present(yamd_shell *shell, yamd_ui *ui, bool on) {
    if (shell->enlarge_sw_present == on) return;
    if (!ui || !yamd_ui_is_registered(ui)) return;
    /* Textures belong to the active renderer: drop and rebuild on the new one. */
    shell_enlarge_free_texture(shell);
    shell->enlarge_dirty = 1;
    if (!yamd_ui_set_present_software(ui, on ? 1 : 0)) return;
    shell->enlarge_sw_present = on;
}

static void shell_enlarge_end_sw_present(yamd_shell *shell, yamd_ui *ui) {
    shell->enlarge_sw_restore_at = 0.0;
    if (shell->enlarge_sw_present) {
        if (ui && yamd_ui_is_registered(ui)) yamd_ui_set_offstage_size(ui, 0, 0);
        shell_enlarge_apply_sw_present(shell, ui, false);
    }
    shell->enlarge_doc_hold = false;
    shell->enlarge_fs_phase = 0;
}

static void shell_enlarge_restore_fs(yamd_shell *shell) {
    if (!shell) return;
    /* Flip the presentation flag before resizing the OS window so any frame
     * triggered by the resize already draws the windowed viewer layout. */
    bool was_present = shell->enlarge_present;
    shell->enlarge_present = false;
    shell->enlarge_present_req = false;
    if (was_present) shell->enlarge_view_snap_frames = 3;
    if (shell->enlarge_os_fs_owned) {
        if (shell->enlarge_ui_ptr && yamd_ui_is_registered(shell->enlarge_ui_ptr)) {
            yamd_ui_set_fullscreen(shell->enlarge_ui_ptr, 0);
        }
        shell->enlarge_os_fs_owned = false;
    }
}

static cui_ctx *ctx_for_enlarge(const yamd_shell *shell) {
    return shell && shell->enlarge_ui_ptr && yamd_ui_is_registered(shell->enlarge_ui_ptr)
               ? yamd_ui_ctx(shell->enlarge_ui_ptr) : NULL;
}

static void shell_enlarge_close_color_pop(yamd_shell *shell, cui_ctx *ctx) {
    if (!shell) return;
    if (ctx && shell->enlarge_color_picker_id)
        cui_color_picker_set_open(ctx, shell->enlarge_color_picker_id, false);
    shell->enlarge_color_pop = false;
    memset(shell->enlarge_color_pop_rect, 0, sizeof shell->enlarge_color_pop_rect);
}

void yamd_shell_enlarge_close(yamd_shell *shell) {
    if (!shell) return;
    shell_enlarge_draft_reset(shell);
    shell_enlarge_text_clear(shell);
    shell_enlarge_end_sw_present(shell, (shell->enlarge_ui_ptr && yamd_ui_is_registered(shell->enlarge_ui_ptr))
                                            ? shell->enlarge_ui_ptr : NULL);
    shell_enlarge_restore_fs(shell);
    shell_enlarge_free_texture(shell);
    shell->enlarge_an = NULL;
    shell->enlarge_selected_id = 0;
    shell->enlarge_erase_hover_id = 0;
    shell_enlarge_close_color_pop(shell, shell->enlarge_ui_ptr && yamd_ui_is_registered(shell->enlarge_ui_ptr)
                                             ? yamd_ui_ctx(shell->enlarge_ui_ptr) : NULL);
    shell->enlarge_color_picker_id = 0;
    shell->enlarge_color_close_pending = false;
    shell->enlarge_present_req = false;
    shell->enlarge_view_snap_frames = 0;
    shell->enlarge_png_picker_open = false;
    shell->enlarge_export_pending = 0;
    yamd_an_overlay_reset(&shell->enlarge_an_overlay);
    shell->enlarge_open = false;
    shell->enlarge_dirty = 0;
    shell->enlarge_zoom = shell->enlarge_cx = shell->enlarge_cy = 0.0f;
    shell->enlarge_space_down = false;
    shell->enlarge_esc_pending = false;
    shell->enlarge_tool_key_pending = -1;
    shell->enlarge_zoom_key_pending = 0;
    shell->enlarge_undo_pending = shell->enlarge_redo_pending = false;
    shell->enlarge_delete_pending = shell->enlarge_fs_key_pending = false;
    memset(shell->enlarge_mdown_prev, 0, sizeof shell->enlarge_mdown_prev);
    if (shell->enlarge_hook_installed && yamd_ui_is_registered(shell->enlarge_ui_ptr))
        yamd_ui_set_modal_key_hook(shell->enlarge_ui_ptr, NULL, NULL);
    shell->enlarge_hook_installed = false;
}

void yamd_shell_enlarge_open(yamd_shell *shell, int kind, int block_index,
                             size_t src_start, size_t src_end) {
    if (!shell) return;
    if (shell->diagram_board_open) {
        shell->diagram_board_open = false;
        yamd_diag_board_free(&shell->diagram_board);
    }
    shell_enlarge_draft_reset(shell);
    shell_enlarge_text_clear(shell);
    shell_enlarge_end_sw_present(shell, (shell->enlarge_ui_ptr && yamd_ui_is_registered(shell->enlarge_ui_ptr))
                                            ? shell->enlarge_ui_ptr : NULL);
    shell_enlarge_restore_fs(shell);
    shell->enlarge_kind = kind;
    shell->enlarge_block = block_index;
    shell->enlarge_src_start = src_start;
    shell->enlarge_src_end = src_end;
    shell->enlarge_an = NULL;
    shell->enlarge_doc_key[0] = '\0';
    shell->enlarge_selected_id = 0;
    shell->enlarge_erase_hover_id = 0;
    shell_enlarge_close_color_pop(shell, shell->enlarge_ui_ptr && yamd_ui_is_registered(shell->enlarge_ui_ptr)
                                             ? yamd_ui_ctx(shell->enlarge_ui_ptr) : NULL);
    shell->enlarge_color_picker_id = 0;
    shell->enlarge_color_close_pending = false;
    shell->enlarge_present_req = false;
    shell->enlarge_view_snap_frames = 0;
    shell->enlarge_tool = YAMD_AN_TOOL_SELECT;
    shell->enlarge_export_msg[0] = '\0';
    shell->enlarge_export_msg_frames = 0;
    shell->enlarge_toolbar_rect[0] = shell->enlarge_toolbar_rect[1] = 0.0f;
    shell->enlarge_toolbar_rect[2] = shell->enlarge_toolbar_rect[3] = 0.0f;
    yamd_an_overlay_reset(&shell->enlarge_an_overlay);
    shell->enlarge_space_down = false;
    shell->enlarge_esc_pending = false;
    shell->enlarge_tool_key_pending = -1;
    shell->enlarge_zoom_key_pending = 0;
    shell->enlarge_undo_pending = shell->enlarge_redo_pending = false;
    shell->enlarge_delete_pending = shell->enlarge_fs_key_pending = false;
    memset(shell->enlarge_mdown_prev, 0, sizeof shell->enlarge_mdown_prev);
    shell->enlarge_zoom = shell->enlarge_cx = shell->enlarge_cy = 0.0f;
    shell->enlarge_dirty = 1;
    shell->enlarge_open = true;
    shell->press_active = 0;
    shell->press_moved = 0;
    shell->click_pending = 0;
}

int yamd_shell_enlarge_open_at(yamd_shell *shell, size_t offset) {
    yamd_doc_view *view;
    int bi, np, i;
    size_t bs = 0, be = 0;
    const yamd_md_node *node;
    const yamd_box *box;
    yamd_doc_view_diagram_preview previews[16];
    if (!shell || !shell->render) return 0;
    view = &shell->view;
    bi = yamd_doc_view_block_at(view, offset);
    if (bi < 0 || !yamd_doc_view_block_box(view, bi)) return 0;
    node = yamd_md_block_at(view->md, bi, &bs, &be);
    (void)node;
    np = yamd_doc_view_diagram_previews(view, previews, 16);
    for (i = 0; i < np; i++) {
        if (previews[i].index == bi) {
            yamd_shell_enlarge_open(shell, YAMD_ENLARGE_DIAGRAM, bi, 0, 0);
            return 1;
        }
    }
    box = yamd_doc_view_block_box(view, bi);
    if (box && box->role == YAMD_BOX_ROLE_TABLE) {
        yamd_shell_enlarge_open(shell, YAMD_ENLARGE_TABLE, bi, 0, 0);
        return 1;
    }
    if (yamd_doc_view_code_block_box(view, bi, NULL, NULL, NULL, NULL)) {
        yamd_shell_enlarge_open(shell, YAMD_ENLARGE_CODE, bi, 0, 0);
        return 1;
    }
    return 0;
}

/* Renders the target into an offscreen texture for cui_image_viewer_ex:
 * pictures use their native decoded pixels, blocks use a supersampled vector
 * render (2x by default, reduced only when texture/memory limits need it) so
 * zooming in keeps text and lines sharp. For code blocks the render column is
 * widened to the natural longest-line width so an unwrapped long line is fully
 * visible inside the card when panned. */
static int shell_enlarge_save_base(yamd_shell *shell, const unsigned char *px, int w, int h) {
    size_t bytes;
    unsigned char *copy;
    if (!px || w <= 0 || h <= 0) return 0;
    bytes = (size_t)w * (size_t)h * 4u;
    copy = (unsigned char *)malloc(bytes);
    if (!copy) return 0;
    memcpy(copy, px, bytes);
    shell->enlarge_base_rgba = copy;
    shell->enlarge_base_w = w;
    shell->enlarge_base_h = h;
    return 1;
}

static int shell_enlarge_build_texture(yamd_shell *shell, yamd_ui *ui) {
    const yamd_box *box = NULL, *target = NULL;
    yamd_render_options ropts;
    yamd_canvas canvas;
    double rw = 0.0, th = 0.0, pad = 12.0, lw, lh, s;
    int pw, ph;
    const unsigned char *rgba = NULL;
    int iw = 0, ih = 0;
    yamd_ui_image tex;

    shell_enlarge_free_texture(shell);
    shell->enlarge_tex = YAMD_UI_IMAGE_NONE;
    shell->enlarge_tex_ui = NULL;

    if (shell->enlarge_kind == YAMD_ENLARGE_IMAGE) {
        if (!yamd_doc_view_image_native_pixels(&shell->view, shell->enlarge_src_start,
                                               shell->enlarge_src_end, &rgba, &iw, &ih) ||
            iw <= 0 || ih <= 0)
            return 0;
        tex = yamd_ui_image_create(ui, iw, ih, rgba);
        if (tex == YAMD_UI_IMAGE_NONE) return 0;
        (void)shell_enlarge_save_base(shell, rgba, iw, ih);
        shell->enlarge_tex = tex;
        shell->enlarge_tex_ui = ui;
        shell->enlarge_tex_w = shell->enlarge_img_w = iw;
        shell->enlarge_tex_h = shell->enlarge_img_h = ih;
        return 1;
    }

    box = yamd_doc_view_block_box(&shell->view, shell->enlarge_block);
    if (!box) return 0;
    if (shell->enlarge_kind == YAMD_ENLARGE_DIAGRAM) {
        target = yamd_doc_view_diagram_canvas_box(&shell->view, shell->enlarge_block);
        if (!target) target = box;
    } else {
        target = box;
    }
    th = target->h;
    if (shell->enlarge_kind == YAMD_ENLARGE_CODE) {
        rw = box->w;
        if (shell->view.content_width > rw) rw = shell->view.content_width;
    } else {
        rw = target->w;
    }
    if (rw < 120.0) rw = 120.0;
    if (th < 40.0) th = 40.0;
    lw = rw + pad * 2.0;
    lh = th + pad * 2.0;
    s = 2.0;
    while (s > 0.5 &&
           (lw * s > 7800.0 || lh * s > 7800.0 || lw * lh * s * s > 30000000.0))
        s *= 0.5;
    pw = (int)(lw * s + 0.5);
    ph = (int)(lh * s + 0.5);
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;

    memset(&canvas, 0, sizeof canvas);
    if (yamd_canvas_init(&canvas, pw, ph) != 0) return 0;
    yamd_render_fill_page(&shell->view.theme, &canvas);
    yamd_render_options_init(&ropts);
    ropts.scale = s;
    ropts.width = rw;
    ropts.origin_y = 0.0;
    ropts.viewport = 0.0;
    ropts.glyph_cache = shell->view.glyphs;
    ropts.image_pixels = yamd_image_cache_pixels;
    ropts.image_ctx = yamd_doc_view_image_cache(&shell->view);
    (void)yamd_render_block(&shell->view.theme, target, pad, pad, shell->view.fonts, &ropts,
                            &canvas);
    tex = yamd_ui_image_create(ui, pw, ph, canvas.pixels);
    if (tex != YAMD_UI_IMAGE_NONE) (void)shell_enlarge_save_base(shell, canvas.pixels, pw, ph);
    yamd_canvas_free(&canvas);
    if (tex == YAMD_UI_IMAGE_NONE) return 0;
    shell->enlarge_tex = tex;
    shell->enlarge_tex_ui = ui;
    shell->enlarge_tex_w = pw;
    shell->enlarge_tex_h = ph;
    shell->enlarge_img_w = (int)(lw + 0.5);
    shell->enlarge_img_h = (int)(lh + 0.5);
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Enlarge annotations and presentation helpers                             */
/* ------------------------------------------------------------------------ */

static bool shell_enlarge_rect_has(const float r[4], float x, float y) {
    return r[2] > 0.0f && r[3] > 0.0f && x >= r[0] && x <= r[0] + r[2] &&
           y >= r[1] && y <= r[1] + r[3];
}

static bool shell_enlarge_cui_rect_has(cui_rect r, float x, float y) {
    return r.w > 0.0f && r.h > 0.0f && x >= r.x && x <= r.x + r.w &&
           y >= r.y && y <= r.y + r.h;
}

static bool shell_enlarge_text_is_blank(const char *s) {
    if (!s) return true;
    while (*s) {
        char c = *s++;
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return false;
    }
    return true;
}

static void shell_enlarge_commit_text(yamd_shell *shell) {
    if (!shell || !shell->enlarge_text_editing) return;
    if (shell->enlarge_an && !shell_enlarge_text_is_blank(shell->enlarge_text_buf)) {
        yamd_an_item it;
        yamd_an_item_init(&it);
        it.kind = YAMD_AN_KIND_TEXT;
        it.r = shell->enlarge_color.r;
        it.g = shell->enlarge_color.g;
        it.b = shell->enlarge_color.b;
        it.a = 255;
        it.width = yamd_an_width_step(shell->enlarge_width_idx);
        it.font_size = YAMD_AN_FONT_SIZE;
        it.x0 = shell->enlarge_text_lx;
        it.y0 = shell->enlarge_text_ly;
        it.text = shell->enlarge_text_buf;
        (void)yamd_an_doc_add(shell->enlarge_an, &it);
    }
    shell_enlarge_text_clear(shell);
}

static void shell_enlarge_start_text(yamd_shell *shell, float lx, float ly) {
    if (shell->enlarge_text_editing) shell_enlarge_commit_text(shell);
    shell->enlarge_text_editing = true;
    shell->enlarge_text_buf[0] = '\0';
    shell->enlarge_text_lx = lx;
    shell->enlarge_text_ly = ly;
    shell->enlarge_text_focus_request = true;
}

void yamd_shell_enlarge_set_tool(yamd_shell *shell, int tool) {
    if (!shell || tool < 0 || tool >= YAMD_AN_TOOL_COUNT) return;
    shell_enlarge_draft_reset(shell);
    shell->enlarge_tool = tool;
    shell->enlarge_color_close_pending = shell->enlarge_color_pop;
    shell->enlarge_color_pop = false;
    shell->enlarge_erase_hover_id = 0;
    if (tool != YAMD_AN_TOOL_SELECT) shell->enlarge_selected_id = 0;
}

/* Requests are applied in the pre_frame hook before CUI reads window metrics, so
 * OS fullscreen resize and borderless modal layout land in the same frame. */
static void shell_enlarge_request_present(yamd_shell *shell, bool on) {
    bool cur;
    if (!shell) return;
    cur = shell->enlarge_present_req ? shell->enlarge_present_target : shell->enlarge_present;
    on = on ? true : false;
    if (cur == on && !shell->enlarge_present_req) return;
    if (shell->enlarge_present_req && shell->enlarge_present_target == on) return;
    shell->enlarge_present_target = on;
    shell->enlarge_present_req = true;
}

static void shell_enlarge_apply_present(yamd_shell *shell, yamd_ui *ui, bool on) {
    if (!shell) return;
    shell->enlarge_present_req = false;
    shell->enlarge_fs_phase = 0;
    if (shell->enlarge_present == on) return;
    shell->enlarge_present_toolbar_idle = 0;
    shell_enlarge_draft_reset(shell);
    shell_enlarge_close_color_pop(shell, ui && yamd_ui_is_registered(ui) ? yamd_ui_ctx(ui) : NULL);
    /* Publish the presentation state and view snap before the OS window
     * resize so no intermediate frame pairs the old fit with the new size. */
    shell->enlarge_present = on;
    shell->enlarge_view_snap_frames = 3;
    shell->enlarge_doc_hold = true;
    if (on) {
        /* Legacy WGL rebuilds its swap chain on fullscreen resize and stalls for
         * ~0.3 s with black frames. Route frames through the software presenter
         * (GDI/DWM redirection surface) across the size change instead. */
        shell->enlarge_sw_restore_at = 0.0;
        shell_enlarge_apply_sw_present(shell, ui, true);
        if (ui && !yamd_ui_fullscreen(ui)) {
            if (yamd_ui_set_fullscreen(ui, 1)) shell->enlarge_os_fs_owned = true;
        }
    } else {
        shell_enlarge_restore_fs(shell);
        if (shell->enlarge_sw_present && ui && yamd_ui_is_registered(ui) && yamd_ui_ctx(ui)) {
            /* No offstage frame to present (headless or no target size): stay on
             * the software presenter while DWM rebinds the restored surface. */
            shell->enlarge_sw_restore_at = cui_time(yamd_ui_ctx(ui)) + 0.25;
        } else {
            shell_enlarge_end_sw_present(shell, ui);
        }
    }
}

/* Two-phase transition for a real window: while the window still shows the old
 * frame, the target-size frame is rasterized offstage by the software presenter;
 * once it is ready the window is resized and that complete frame is presented in
 * the same turn. The resized window is never composed unfilled, and WGL never
 * rebuilds a swap chain across the size change. */
static bool shell_enlarge_begin_present(yamd_shell *shell, yamd_ui *ui, bool on) {
    cui_ctx *ctx = (ui && yamd_ui_is_registered(ui)) ? yamd_ui_ctx(ui) : NULL;
    int tw = 0, th = 0, cw = 0, ch = 0;
    bool resize;
    if (!shell || !ctx) return false;
    if (shell->enlarge_present == on) {
        shell->enlarge_present_req = false;
        return true;
    }
    resize = on ? !yamd_ui_fullscreen(ui) : shell->enlarge_os_fs_owned;
    if (!resize) return false;
    if (on) {
        if (!yamd_ui_monitor_pixel_size(ui, &tw, &th) || !yamd_ui_client_pixel_size(ui, &cw, &ch) ||
            tw <= 0 || th <= 0 || cw <= 0 || ch <= 0)
            return false;
    } else {
        tw = shell->enlarge_windowed_pw;
        th = shell->enlarge_windowed_ph;
        if (tw <= 0 || th <= 0) return false;
    }
    shell_enlarge_apply_sw_present(shell, ui, true);
    if (!shell->enlarge_sw_present || !yamd_ui_set_offstage_size(ui, tw, th)) return false;
    shell->enlarge_present_req = false;
    if (on) {
        shell->enlarge_windowed_pw = cw;
        shell->enlarge_windowed_ph = ch;
    }
    shell->enlarge_present_toolbar_idle = 0;
    shell_enlarge_draft_reset(shell);
    shell_enlarge_close_color_pop(shell, ctx);
    shell->enlarge_present = on;
    shell->enlarge_view_snap_frames = 3;
    shell->enlarge_doc_hold = true;
    shell->enlarge_sw_restore_at = 0.0;
    shell->enlarge_fs_target_on = on;
    shell->enlarge_fs_w = tw;
    shell->enlarge_fs_h = th;
    shell->enlarge_fs_phase = 1;
    cui_request_redraw(ctx);
    return true;
}

static void shell_enlarge_apply_fs_transition(yamd_shell *shell, yamd_ui *ui) {
    bool on;
    int cw = 0, ch = 0, covered = 0;
    if (!shell || !ui || !yamd_ui_is_registered(ui)) return;
    on = shell->enlarge_fs_target_on;
    /* Freeze the picture while the window resizes and adopts the offstage frame:
     * entering, the curtain is that target-size frame itself; leaving, the screen as
     * it stands. The window draws a normal frame behind it and the curtain lifts
     * only once the compositor has that frame, so no intermediate frame shows. */
    if (on) {
        const void *px = NULL;
        int pw = 0, ph = 0, ps = 0;
        if (yamd_ui_offstage_pixels(ui, &px, &pw, &ph, &ps))
            covered = yamd_ui_cover_show_frame(ui, px, pw, ph, ps);
    }
    if (!covered) (void)yamd_ui_cover_show(ui);
    if (on) {
        if (!yamd_ui_fullscreen(ui) && yamd_ui_set_fullscreen(ui, 1)) shell->enlarge_os_fs_owned = true;
    } else {
        shell_enlarge_restore_fs(shell);
    }
    if (yamd_ui_client_pixel_size(ui, &cw, &ch) && cw == shell->enlarge_fs_w && ch == shell->enlarge_fs_h)
        (void)yamd_ui_present_offstage(ui);
    yamd_ui_update_window(ui);
    yamd_ui_set_offstage_size(ui, 0, 0);
    shell->enlarge_fs_phase = on ? 3 : 2;
    shell->enlarge_doc_hold = true;
    if (yamd_ui_ctx(ui)) cui_request_redraw(yamd_ui_ctx(ui));
}

/* Leaving presentation fullscreen: freeze the screen first, restore the windowed
 * window under the cover and let the ordinary renderer draw the next frame; the
 * cover lifts in pre_frame once that frame has been swapped. */
static bool shell_enlarge_begin_exit_cover(yamd_shell *shell, yamd_ui *ui) {
    if (!shell || !ui || !yamd_ui_is_registered(ui)) return false;
    if (!shell->enlarge_present || !shell->enlarge_os_fs_owned) return false;
    if (!yamd_ui_cover_show(ui)) return false;
    shell->enlarge_present_req = false;
    shell_enlarge_restore_fs(shell);
    if (shell->enlarge_sw_present) shell_enlarge_apply_sw_present(shell, ui, false);
    shell->enlarge_fs_phase = 2;
    shell->enlarge_doc_hold = false;
    if (yamd_ui_ctx(ui)) cui_request_redraw(yamd_ui_ctx(ui));
    return true;
}

static void shell_enlarge_finish_exit_transition(yamd_shell *shell, yamd_ui *ui) {
    shell->enlarge_fs_phase = 0;
    if (shell->enlarge_sw_present) shell_enlarge_apply_sw_present(shell, ui, false);
    shell->enlarge_doc_hold = false;
    if (ui && yamd_ui_is_registered(ui) && yamd_ui_ctx(ui)) cui_request_redraw(yamd_ui_ctx(ui));
}

void yamd_shell_enlarge_set_present(yamd_shell *shell, int on) {
    shell_enlarge_request_present(shell, on != 0);
}

void yamd_shell_enlarge_pre_frame(yamd_shell *shell, yamd_ui *ui) {
    if (!shell) return;
    shell->enlarge_pre_frame_active = true;
    if (shell->enlarge_sw_restore_at > 0.0) {
        cui_ctx *ctx = (ui && yamd_ui_is_registered(ui)) ? yamd_ui_ctx(ui) : NULL;
        if (!shell->enlarge_open || shell->enlarge_present || !ctx ||
            cui_time(ctx) >= shell->enlarge_sw_restore_at) {
            shell_enlarge_end_sw_present(shell, ui);
        } else {
            cui_request_redraw(ctx);
        }
    }
    if (!shell->enlarge_open) {
        shell->enlarge_fs_key_pending = false;
        shell->enlarge_present_req = false;
        shell->enlarge_fs_phase = 0;
        shell->enlarge_doc_hold = false;
        yamd_ui_cover_hide();
        return;
    }
    if (shell->enlarge_fs_key_pending) {
        bool cur = shell->enlarge_present_req ? shell->enlarge_present_target : shell->enlarge_present;
        shell->enlarge_fs_key_pending = false;
        if (shell->enlarge_fs_phase == 0) shell_enlarge_request_present(shell, !cur);
    }
    if (shell->enlarge_fs_phase == 1) {
        if (ui && yamd_ui_is_registered(ui)) {
            if (yamd_ui_offstage_ready(ui)) shell_enlarge_apply_fs_transition(shell, ui);
            else if (yamd_ui_ctx(ui)) cui_request_redraw(yamd_ui_ctx(ui));
        }
    } else if (shell->enlarge_fs_phase == 2) {
        if (shell->enlarge_sw_present) shell_enlarge_finish_exit_transition(shell, ui);
        if (ui && yamd_ui_is_registered(ui)) {
            yamd_ui_sync_frame(ui);
            yamd_ui_cover_hide();
        }
        shell->enlarge_fs_phase = 0;
    } else if (shell->enlarge_fs_phase == 3) {
        if (ui && yamd_ui_is_registered(ui)) {
            yamd_ui_sync_frame(ui);
            yamd_ui_cover_hide();
        }
        shell->enlarge_fs_phase = 0;
    }
    if (shell->enlarge_present_req && shell->enlarge_fs_phase == 0) {
        bool on = shell->enlarge_present_target;
        if (!on && shell_enlarge_begin_exit_cover(shell, ui)) {
            /* the cover lifts in pre_frame once the restored frame is on screen */
        } else if (!shell_enlarge_begin_present(shell, ui, on)) {
            shell_enlarge_apply_present(shell, ui, on);
        }
    }
    if (shell->enlarge_color_close_pending) {
        shell->enlarge_color_close_pending = false;
        shell_enlarge_close_color_pop(shell, ui ? yamd_ui_ctx(ui) : NULL);
    }
}

int yamd_shell_enlarge_export_png(yamd_shell *shell, const char *path, char *err, size_t err_cap) {
    if (!shell || !shell->enlarge_an || !shell->enlarge_base_rgba) {
        if (err && err_cap > 0) {
            snprintf(err, err_cap, "%s", YAMD_T("Preview is not available for this item"));
        }
        return 0;
    }
    return yamd_an_export_png(shell->enlarge_an, shell->enlarge_base_rgba,
                              shell->enlarge_base_w, shell->enlarge_base_h,
                              shell->enlarge_img_w, shell->enlarge_img_h,
                              path, err, err_cap);
}

static bool shell_enlarge_modal_key(void *user, int key, bool down, int mods) {
    yamd_shell *shell = (yamd_shell *)user;
    int tool, zoom;
    if (!shell || !shell->enlarge_open || shell->enlarge_png_picker_open) return false;
    if (shell->conflict_open || shell->close_prompt_open || shell->quick_open_open ||
        shell->fs_prompt_open || shell->export_dialog_open || shell->preferences_open ||
        shell->about_open)
        return false;

    if (key == CUI_KEY_SPACE) {
        if (shell->enlarge_text_editing) return false;
        shell->enlarge_space_down = down;
        return true;
    }
    if (key == CUI_KEY_ESCAPE) {
        if (down) {
            if (shell->enlarge_color_pop) shell->enlarge_color_close_pending = true;
            else shell->enlarge_esc_pending = true;
        }
        return true;
    }
    if (shell->enlarge_text_editing) {
        if (key == CUI_KEY_ENTER && !(mods & CUI_MOD_SHIFT)) {
            if (down) shell->enlarge_text_submit_pending = true;
            return true;
        }
        return false;
    }
    if (key == CUI_KEY_F11) {
        if (down) shell->enlarge_fs_key_pending = true;
        return true;
    }
    if (mods & (CUI_MOD_CTRL | CUI_MOD_SUPER)) {
        if (key == CUI_KEY_Z) {
            if (down) {
                if (mods & CUI_MOD_SHIFT) shell->enlarge_redo_pending = true;
                else shell->enlarge_undo_pending = true;
            }
            return true;
        }
        if (key == CUI_KEY_Y) {
            if (down) shell->enlarge_redo_pending = true;
            return true;
        }
        return false;
    }
    if (mods & CUI_MOD_ALT) return false;
    if (key == CUI_KEY_DELETE || key == CUI_KEY_BACKSPACE) {
        if (shell->enlarge_selected_id != 0) {
            if (down) shell->enlarge_delete_pending = true;
            return true;
        }
        return false;
    }
    tool = yamd_an_key_to_tool(key, mods, false);
    if (tool != YAMD_AN_TOOL_COUNT) {
        if (down) shell->enlarge_tool_key_pending = tool;
        return true;
    }
    zoom = yamd_an_key_to_zoom(key, mods, false);
    if (zoom != 0) {
        if (down) shell->enlarge_zoom_key_pending = zoom;
        return true;
    }
    return false;
}

static void shell_enlarge_attach_cache(yamd_shell *shell, const yamd_shell_frame *frame) {
    char key[1024];
    long long key_index;
    const char *path = NULL;
    if (!shell) return;
    if (frame && frame->doc && frame->doc->path && frame->doc->path[0]) {
        path = frame->doc->path;
        snprintf(key, sizeof key, "%s", path);
    } else {
        snprintf(key, sizeof key, "#tab:%u", frame ? (unsigned)frame->active_tab_id : 0u);
    }
    if (shell->enlarge_an && strcmp(shell->enlarge_doc_key, key) == 0) return;
    key_index = shell->enlarge_kind == YAMD_ENLARGE_IMAGE
                    ? (long long)shell->enlarge_src_start
                    : (long long)shell->enlarge_block;
    shell->enlarge_an =
        yamd_an_cache_attach(&shell->enlarge_an_cache, key, shell->enlarge_kind, key_index,
                             shell->enlarge_src_end);
    snprintf(shell->enlarge_doc_key, sizeof shell->enlarge_doc_key, "%s", key);
    shell->enlarge_selected_id = 0;
    shell_enlarge_close_color_pop(shell, ctx_for_enlarge(shell));
    shell_enlarge_text_clear(shell);

    /* Default PNG export folder and file name come from the document name. */
    if (path) {
        const char *slash = strrchr(path, '/');
        const char *bslash = strrchr(path, '\\');
        const char *sep = slash;
        const char *base, *dot;
        size_t dlen, blen;
        if (bslash && (!sep || bslash > sep)) sep = bslash;
        if (sep) {
            dlen = (size_t)(sep - path);
            if (dlen >= sizeof(shell->enlarge_png_dir)) dlen = sizeof(shell->enlarge_png_dir) - 1;
            memcpy(shell->enlarge_png_dir, path, dlen);
            shell->enlarge_png_dir[dlen] = '\0';
            base = sep + 1;
        } else {
            shell->enlarge_png_dir[0] = '\0';
            base = path;
        }
        blen = strlen(base);
        dot = strrchr(base, '.');
        if (dot && dot > base) blen = (size_t)(dot - base);
        if (blen == 0) snprintf(shell->enlarge_png_name, sizeof shell->enlarge_png_name, "annotated.png");
        else
            snprintf(shell->enlarge_png_name, sizeof shell->enlarge_png_name, "%.*s-annotated.png",
                     (int)blen, base);
    } else if (!shell->enlarge_png_name[0]) {
        snprintf(shell->enlarge_png_name, sizeof shell->enlarge_png_name, "annotated.png");
    }
}

static void shell_enlarge_apply_zoom_key(yamd_shell *shell) {
    int zk = shell->enlarge_zoom_key_pending;
    float vw, vh, fit, zmin, zmax, zcur, nz;
    shell->enlarge_zoom_key_pending = 0;
    if (zk == 0 || shell->enlarge_img_w <= 0 || shell->enlarge_img_h <= 0) return;
    vw = shell->enlarge_an_overlay.view_rect[2];
    vh = shell->enlarge_an_overlay.view_rect[3];
    if (vw < 40.0f || vh < 40.0f) return;
    fit = vw / (float)shell->enlarge_img_w;
    if (vh / (float)shell->enlarge_img_h < fit) fit = vh / (float)shell->enlarge_img_h;
    zmin = fit < 1.0f ? fit : 1.0f;
    zmax = fit > 16.0f ? fit : 16.0f;
    if (zk == 2) { /* fit */
        shell->enlarge_zoom = 0.0f;
        return;
    }
    zcur = shell->enlarge_zoom > 0.0f ? shell->enlarge_zoom : fit;
    nz = zk == 3 ? 1.0f : (zk == 1 ? zcur * 1.25f : zcur / 1.25f);
    if (nz < zmin) nz = zmin;
    if (nz > zmax) nz = zmax;
    shell->enlarge_zoom = nz;
}

static void shell_enlarge_process_pending(yamd_shell *shell, cui_ctx *ctx, yamd_ui *ui) {
    int act, tool = shell->enlarge_tool_key_pending;
    shell->enlarge_tool_key_pending = -1;
    if (shell->enlarge_color_close_pending) {
        shell->enlarge_color_close_pending = false;
        shell_enlarge_close_color_pop(shell, ctx);
    }
    if (shell->enlarge_fs_key_pending) {
        bool cur = shell->enlarge_present_req ? shell->enlarge_present_target : shell->enlarge_present;
        shell->enlarge_fs_key_pending = false;
        shell_enlarge_request_present(shell, !cur);
    }
    if (shell->enlarge_esc_pending) {
        shell->enlarge_esc_pending = false;
        if (shell->enlarge_text_editing) {
            shell_enlarge_text_clear(shell);
            cui_focus_id(ctx, 0);
            return;
        }
        if (shell->enlarge_drafting || shell->enlarge_manual_pan) {
            shell->enlarge_drafting = false;
            shell->enlarge_draft_n = 0;
            shell->enlarge_manual_pan = false;
            return;
        }
        if (shell->enlarge_moving_item) {
            if (shell->enlarge_an)
                yamd_an_doc_move(shell->enlarge_an, shell->enlarge_move_id,
                                 -shell->enlarge_move_total_dx, -shell->enlarge_move_total_dy);
            shell->enlarge_moving_item = false;
            shell->enlarge_move_total_dx = shell->enlarge_move_total_dy = 0.0f;
            return;
        }
        if (shell->enlarge_erasing) {
            if (shell->enlarge_an) yamd_an_doc_end_batch(shell->enlarge_an);
            shell->enlarge_erasing = false;
            return;
        }
        act = yamd_an_escape_action(false, false, shell->enlarge_present, shell->enlarge_tool,
                                    shell->enlarge_selected_id != 0);
        if (act == YAMD_AN_ESC_EXIT_PRESENT) {
            shell_enlarge_request_present(shell, false);
            if (!shell->enlarge_pre_frame_active)
                shell_enlarge_apply_present(shell, ui, false);
            return;
        }
        if (act == YAMD_AN_ESC_TO_SELECT) {
            yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_SELECT);
            return;
        }
        if (act == YAMD_AN_ESC_CLEAR_SELECTION) {
            shell->enlarge_selected_id = 0;
            return;
        }
        yamd_shell_enlarge_close(shell);
        return;
    }
    if (shell->enlarge_text_submit_pending) {
        shell->enlarge_text_submit_pending = false;
        shell_enlarge_commit_text(shell);
        cui_focus_id(ctx, 0);
    }
    if (tool >= 0) {
        if (shell->enlarge_text_editing) shell_enlarge_commit_text(shell);
        yamd_shell_enlarge_set_tool(shell, tool);
    }
    if (shell->enlarge_undo_pending) {
        shell->enlarge_undo_pending = false;
        if (shell->enlarge_an) yamd_an_doc_undo(shell->enlarge_an);
        shell->enlarge_selected_id = 0;
    }
    if (shell->enlarge_redo_pending) {
        shell->enlarge_redo_pending = false;
        if (shell->enlarge_an) yamd_an_doc_redo(shell->enlarge_an);
        shell->enlarge_selected_id = 0;
    }
    if (shell->enlarge_delete_pending) {
        shell->enlarge_delete_pending = false;
        if (shell->enlarge_an && shell->enlarge_selected_id != 0) {
            yamd_an_doc_remove(shell->enlarge_an, shell->enlarge_selected_id);
        }
        shell->enlarge_selected_id = 0;
    }
    if (shell->enlarge_zoom_key_pending) shell_enlarge_apply_zoom_key(shell);
}

static void shell_enlarge_draft_push(yamd_shell *shell, float lx, float ly) {
    if (shell->enlarge_draft_n >= 8192) return;
    if (shell->enlarge_draft_n == shell->enlarge_draft_cap) {
        int ncap = shell->enlarge_draft_cap > 0 ? shell->enlarge_draft_cap * 2 : 256;
        float *np;
        if (ncap > 8192) ncap = 8192;
        np = (float *)realloc(shell->enlarge_draft_pts, (size_t)ncap * 2u * sizeof(float));
        if (!np) return;
        shell->enlarge_draft_pts = np;
        shell->enlarge_draft_cap = ncap;
    }
    shell->enlarge_draft_pts[(size_t)shell->enlarge_draft_n * 2u] = lx;
    shell->enlarge_draft_pts[(size_t)shell->enlarge_draft_n * 2u + 1u] = ly;
    shell->enlarge_draft_n++;
}

static void shell_enlarge_commit_stroke(yamd_shell *shell) {
    if (shell->enlarge_an && shell->enlarge_draft_n >= 2) {
        yamd_an_item it;
        yamd_an_item_init(&it);
        it.kind = YAMD_AN_KIND_STROKE;
        it.highlighter = shell->enlarge_tool == YAMD_AN_TOOL_HIGHLIGHTER;
        it.r = shell->enlarge_color.r;
        it.g = shell->enlarge_color.g;
        it.b = shell->enlarge_color.b;
        it.a = 255;
        it.width = yamd_an_width_step(shell->enlarge_width_idx);
        it.pts = shell->enlarge_draft_pts;
        it.npts = shell->enlarge_draft_n;
        (void)yamd_an_doc_add(shell->enlarge_an, &it);
    }
    shell->enlarge_drafting = false;
    shell->enlarge_draft_n = 0;
}

static void shell_enlarge_commit_shape(yamd_shell *shell) {
    float x0 = shell->enlarge_shape_x0, y0 = shell->enlarge_shape_y0;
    float x1 = shell->enlarge_shape_x1, y1 = shell->enlarge_shape_y1;
    int kind = shell->enlarge_tool == YAMD_AN_TOOL_RECT ? YAMD_AN_KIND_RECT
               : shell->enlarge_tool == YAMD_AN_TOOL_ELLIPSE ? YAMD_AN_KIND_ELLIPSE
                                                            : YAMD_AN_KIND_ARROW;
    bool ok;
    if (kind == YAMD_AN_KIND_ARROW) {
        float dx = x1 - x0, dy = y1 - y0;
        ok = sqrtf(dx * dx + dy * dy) >= 5.0f;
    } else {
        ok = fabsf(x1 - x0) >= 3.0f && fabsf(y1 - y0) >= 3.0f;
    }
    if (ok && shell->enlarge_an) {
        yamd_an_item it;
        yamd_an_item_init(&it);
        it.kind = kind;
        it.r = shell->enlarge_color.r;
        it.g = shell->enlarge_color.g;
        it.b = shell->enlarge_color.b;
        it.a = 255;
        it.width = yamd_an_width_step(shell->enlarge_width_idx);
        if (kind == YAMD_AN_KIND_ARROW) {
            it.x0 = x0; it.y0 = y0; it.x1 = x1; it.y1 = y1;
        } else {
            it.x0 = x0 < x1 ? x0 : x1;
            it.y0 = y0 < y1 ? y0 : y1;
            it.x1 = x0 > x1 ? x0 : x1;
            it.y1 = y0 > y1 ? y0 : y1;
        }
        (void)yamd_an_doc_add(shell->enlarge_an, &it);
    }
    shell->enlarge_drafting = false;
}

static void shell_enlarge_sync_mdown(yamd_shell *shell, cui_ctx *ctx) {
    shell->enlarge_mdown_prev[CUI_MOUSE_LEFT] = cui_mouse_down(ctx, CUI_MOUSE_LEFT);
    shell->enlarge_mdown_prev[CUI_MOUSE_RIGHT] = cui_mouse_down(ctx, CUI_MOUSE_RIGHT);
    shell->enlarge_mdown_prev[CUI_MOUSE_MIDDLE] = cui_mouse_down(ctx, CUI_MOUSE_MIDDLE);
}

static void shell_enlarge_gestures(yamd_shell *shell, cui_ctx *ctx) {
    yamd_an_overlay *ov = &shell->enlarge_an_overlay;
    cui_rect img_rect, view_r;
    cui_vec2 mp = cui_mouse_pos(ctx);
    float z_eff, lx = 0.0f, ly = 0.0f, tol;
    bool l_down = cui_mouse_down(ctx, CUI_MOUSE_LEFT);
    bool m_down = cui_mouse_down(ctx, CUI_MOUSE_MIDDLE);
    bool l_press = l_down && !shell->enlarge_mdown_prev[CUI_MOUSE_LEFT];
    bool m_press = m_down && !shell->enlarge_mdown_prev[CUI_MOUSE_MIDDLE];
    bool in_view, in_toolbar, in_color_pop, in_text_box, on_overlay, swallow_l = false;
    uint64_t hit_id = 0;

    if (shell->enlarge_tex == YAMD_UI_IMAGE_NONE || ov->image_rect[2] <= 0.0f ||
        ov->view_rect[2] <= 0.0f || shell->enlarge_img_w <= 0 || shell->enlarge_img_h <= 0 ||
        shell->enlarge_view_snap_frames > 0) {
        shell_enlarge_sync_mdown(shell, ctx);
        return;
    }
    img_rect = (cui_rect){ ov->image_rect[0], ov->image_rect[1], ov->image_rect[2], ov->image_rect[3] };
    view_r = (cui_rect){ ov->view_rect[0], ov->view_rect[1], ov->view_rect[2], ov->view_rect[3] };
    in_view = shell_enlarge_cui_rect_has(view_r, mp.x, mp.y);
    in_toolbar = shell_enlarge_rect_has(shell->enlarge_toolbar_rect, mp.x, mp.y);
    in_color_pop = shell->enlarge_color_pop &&
                   shell_enlarge_rect_has(shell->enlarge_color_pop_rect, mp.x, mp.y);
    in_text_box = shell->enlarge_text_editing &&
                  shell_enlarge_rect_has(shell->enlarge_text_box_screen, mp.x, mp.y);
    on_overlay = in_toolbar || in_color_pop || in_text_box;
    z_eff = img_rect.w / (float)shell->enlarge_img_w;
    if (z_eff < 0.01f) z_eff = 1.0f;
    yamd_an_to_logical(img_rect, (float)shell->enlarge_img_w, (float)shell->enlarge_img_h,
                       mp.x, mp.y, &lx, &ly);
    tol = 6.0f / z_eff;

    if (shell->enlarge_color_pop && l_press && !in_color_pop && !in_toolbar) {
        /* CUI popup closes itself on outside mpressed too; do both so gesture
         * state is consistent and the dismissing click never paints on canvas. */
        if (shell->enlarge_color_picker_id)
            cui_color_picker_set_open(ctx, shell->enlarge_color_picker_id, false);
        shell->enlarge_color_pop = false;
        memset(shell->enlarge_color_pop_rect, 0, sizeof shell->enlarge_color_pop_rect);
        swallow_l = true;
    }
    if (shell->enlarge_text_editing && l_press && !in_text_box) {
        shell_enlarge_commit_text(shell);
        if (on_overlay || shell->enlarge_tool != YAMD_AN_TOOL_TEXT || !in_view) swallow_l = true;
    }

    /* Manual pan: middle drag, Space+left drag, or SELECT empty-area left drag. */
    if (!shell->enlarge_manual_pan && !shell->enlarge_drafting && !shell->enlarge_moving_item &&
        !shell->enlarge_erasing && !in_text_box && !in_color_pop) {
        if (m_press && in_view && !in_toolbar) {
            shell->enlarge_manual_pan = true;
            shell->enlarge_pan_button = CUI_MOUSE_MIDDLE;
            shell->enlarge_pan_prev_x = mp.x;
            shell->enlarge_pan_prev_y = mp.y;
        } else if (l_press && in_view && !in_toolbar && shell->enlarge_space_down) {
            shell->enlarge_manual_pan = true;
            shell->enlarge_pan_button = CUI_MOUSE_LEFT;
            shell->enlarge_pan_prev_x = mp.x;
            shell->enlarge_pan_prev_y = mp.y;
        }
    }
    if (shell->enlarge_manual_pan) {
        bool cont = shell->enlarge_pan_button == CUI_MOUSE_MIDDLE ? m_down : l_down;
        if (cont) {
            shell->enlarge_cx -= (mp.x - shell->enlarge_pan_prev_x) / z_eff;
            shell->enlarge_cy -= (mp.y - shell->enlarge_pan_prev_y) / z_eff;
            shell->enlarge_pan_prev_x = mp.x;
            shell->enlarge_pan_prev_y = mp.y;
            cui_set_cursor(ctx, CUI_CURSOR_MOVE);
        } else {
            shell->enlarge_manual_pan = false;
        }
        shell_enlarge_sync_mdown(shell, ctx);
        return;
    }

    switch (shell->enlarge_tool) {
    case YAMD_AN_TOOL_LASER:
        if (l_down && in_view && !on_overlay) {
            yamd_an_laser_push(ov, lx, ly, cui_time(ctx));
        }
        shell->enlarge_erase_hover_id = 0;
        break;
    case YAMD_AN_TOOL_BRUSH:
    case YAMD_AN_TOOL_HIGHLIGHTER:
        shell->enlarge_erase_hover_id = 0;
        if (l_press && in_view && !on_overlay && !swallow_l) {
            shell->enlarge_drafting = true;
            shell->enlarge_draft_n = 0;
            shell_enlarge_draft_push(shell, lx, ly);
        }
        if (shell->enlarge_drafting) {
            if (l_down) {
                int n = shell->enlarge_draft_n;
                if (n > 0) {
                    float px = shell->enlarge_draft_pts[(size_t)(n - 1) * 2u];
                    float py = shell->enlarge_draft_pts[(size_t)(n - 1) * 2u + 1u];
                    float dx = lx - px, dy = ly - py, min_d = 1.2f / z_eff;
                    if (dx * dx + dy * dy >= min_d * min_d) shell_enlarge_draft_push(shell, lx, ly);
                } else {
                    shell_enlarge_draft_push(shell, lx, ly);
                }
            } else {
                shell_enlarge_commit_stroke(shell);
            }
        }
        break;
    case YAMD_AN_TOOL_RECT:
    case YAMD_AN_TOOL_ELLIPSE:
    case YAMD_AN_TOOL_ARROW:
        shell->enlarge_erase_hover_id = 0;
        if (l_press && in_view && !on_overlay && !swallow_l) {
            shell->enlarge_drafting = true;
            shell->enlarge_shape_x0 = shell->enlarge_shape_x1 = lx;
            shell->enlarge_shape_y0 = shell->enlarge_shape_y1 = ly;
        }
        if (shell->enlarge_drafting) {
            shell->enlarge_shape_x1 = lx;
            shell->enlarge_shape_y1 = ly;
            if (!l_down) shell_enlarge_commit_shape(shell);
        }
        break;
    case YAMD_AN_TOOL_ERASER:
        if (in_view && !on_overlay && shell->enlarge_an &&
            yamd_an_hit_test(shell->enlarge_an, lx, ly, tol, &hit_id)) {
            shell->enlarge_erase_hover_id = hit_id;
        } else {
            shell->enlarge_erase_hover_id = 0;
        }
        if (l_press && in_view && !on_overlay && !swallow_l && shell->enlarge_an) {
            shell->enlarge_erasing = true;
            yamd_an_doc_begin_batch(shell->enlarge_an);
            (void)yamd_an_doc_erase_at(shell->enlarge_an, lx, ly, tol);
            shell->enlarge_move_last_lx = lx;
            shell->enlarge_move_last_ly = ly;
        }
        if (shell->enlarge_erasing) {
            if (l_down && shell->enlarge_an) {
                int k;
                float px = shell->enlarge_move_last_lx, py = shell->enlarge_move_last_ly;
                for (k = 1; k <= 4; k++) {
                    float f = (float)k * 0.25f;
                    (void)yamd_an_doc_erase_at(shell->enlarge_an, px + (lx - px) * f,
                                               py + (ly - py) * f, tol);
                }
                shell->enlarge_move_last_lx = lx;
                shell->enlarge_move_last_ly = ly;
            } else {
                if (shell->enlarge_an) yamd_an_doc_end_batch(shell->enlarge_an);
                shell->enlarge_erasing = false;
            }
        }
        break;
    case YAMD_AN_TOOL_SELECT:
        shell->enlarge_erase_hover_id = 0;
        if (l_press && in_view && !on_overlay && !swallow_l) {
            if (shell->enlarge_an && yamd_an_hit_test(shell->enlarge_an, lx, ly, tol, &hit_id)) {
                shell->enlarge_selected_id = hit_id;
                shell->enlarge_moving_item = true;
                shell->enlarge_move_id = hit_id;
                shell->enlarge_move_last_lx = lx;
                shell->enlarge_move_last_ly = ly;
                shell->enlarge_move_total_dx = shell->enlarge_move_total_dy = 0.0f;
            } else {
                shell->enlarge_selected_id = 0;
                shell->enlarge_manual_pan = true;
                shell->enlarge_pan_button = CUI_MOUSE_LEFT;
                shell->enlarge_pan_prev_x = mp.x;
                shell->enlarge_pan_prev_y = mp.y;
            }
        }
        if (shell->enlarge_moving_item) {
            if (l_down && shell->enlarge_an) {
                float dx = lx - shell->enlarge_move_last_lx;
                float dy = ly - shell->enlarge_move_last_ly;
                yamd_an_doc_move(shell->enlarge_an, shell->enlarge_move_id, dx, dy);
                shell->enlarge_move_total_dx += dx;
                shell->enlarge_move_total_dy += dy;
                shell->enlarge_move_last_lx = lx;
                shell->enlarge_move_last_ly = ly;
            } else {
                if (shell->enlarge_an && shell->enlarge_move_id)
                    (void)yamd_an_doc_commit_move(shell->enlarge_an, shell->enlarge_move_id,
                                                  shell->enlarge_move_total_dx,
                                                  shell->enlarge_move_total_dy);
                shell->enlarge_moving_item = false;
                shell->enlarge_move_total_dx = shell->enlarge_move_total_dy = 0.0f;
            }
        }
        break;
    case YAMD_AN_TOOL_TEXT:
        shell->enlarge_erase_hover_id = 0;
        if (l_press && in_view && !on_overlay && !swallow_l) {
            shell_enlarge_start_text(shell, lx, ly);
        }
        break;
    default:
        break;
    }
    shell_enlarge_sync_mdown(shell, ctx);
}

static bool shell_enlarge_tbtn(cui_ctx *ctx, const char *icon, const char *tip, const char *scut,
                               const char *id, bool is_tool, int tool_id, int cur_tool,
                               bool disabled, cui_tone tone) {
    cui_tool_opts to;
    bool on = is_tool && tool_id == cur_tool;
    memset(&to, 0, sizeof to);
    to.tooltip = tip;
    to.shortcut = scut;
    to.toggle = is_tool ? &on : NULL;
    to.disabled = disabled;
    to.tone = tone;
    to.id = id;
    return cui_toolbar_button_ex(ctx, icon, &to);
}

static void shell_enlarge_build_toolbar(yamd_shell *shell, yamd_ui *ui, cui_ctx *ctx, float header_wrap_w) {
    cui_toolbar_opts tbo;
    cui_box wrap;
    cui_id tb_id;
    cui_rect r;
    int cur_tool = shell->enlarge_tool;
    bool can_undo = shell->enlarge_an && yamd_an_can_undo(shell->enlarge_an);
    bool can_redo = shell->enlarge_an && yamd_an_can_redo(shell->enlarge_an);
    bool has_items = shell->enlarge_an && shell->enlarge_an->count > 0;
    const char *width_tip = shell->enlarge_width_idx == 0
                                ? YAMD_T("Line width: thin (2 pt)")
                                : shell->enlarge_width_idx == 2 ? YAMD_T("Line width: thick (6 pt)")
                                                                : YAMD_T("Line width: medium (3.5 pt)");
    bool present_eff = shell->enlarge_present_req ? shell->enlarge_present_target : shell->enlarge_present;
    bool present_toggle = present_eff;
    (void)ui;

    memset(&wrap, 0, sizeof wrap);
    wrap.dir = CUI_ROW;
    /* Explicit wrapper width in the header: CUI's grouped toolbar measures its
     * parent's width to decide overflow, so a CUI_FIT wrapper would feed the
     * shrunk pill width back into itself and collapse more items each frame. */
    wrap.width = header_wrap_w > 0.0f ? CUI_PX(header_wrap_w) : CUI_FILL;
    wrap.justify = CUI_JUSTIFY_CENTER;
    cui_box_begin(ctx, &wrap);

    tb_id = cui_make_id(ctx, "enlarge-toolbar");
    memset(&tbo, 0, sizeof tbo);
    tbo.style = CUI_TOOLBAR_GROUPED;
    tbo.compact = true;
    cui_toolbar_begin(ctx, "enlarge-toolbar", &tbo);

    cui_toolbar_group_begin(ctx);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_MOVE, YAMD_T("Select / Pan"), "V", "AnSelect", true,
                           YAMD_AN_TOOL_SELECT, cur_tool, false, CUI_TONE_ACCENT))
        yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_SELECT);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_PENCIL, YAMD_T("Brush"), "B", "AnBrush", true,
                           YAMD_AN_TOOL_BRUSH, cur_tool, false, CUI_TONE_ACCENT))
        yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_BRUSH);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_SQUARE_PEN, YAMD_T("Highlighter"), "H", "AnHighlight",
                           true, YAMD_AN_TOOL_HIGHLIGHTER, cur_tool, false, CUI_TONE_ACCENT))
        yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_HIGHLIGHTER);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_SQUARE, YAMD_T("Rectangle"), "R", "AnRect", true,
                           YAMD_AN_TOOL_RECT, cur_tool, false, CUI_TONE_ACCENT))
        yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_RECT);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_CIRCLE, YAMD_T("Ellipse"), "O", "AnEllipse", true,
                           YAMD_AN_TOOL_ELLIPSE, cur_tool, false, CUI_TONE_ACCENT))
        yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_ELLIPSE);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_ARROW_UP_RIGHT, YAMD_T("Arrow"), "A", "AnArrow", true,
                           YAMD_AN_TOOL_ARROW, cur_tool, false, CUI_TONE_ACCENT))
        yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_ARROW);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_TYPE, YAMD_T("Text label"), "T", "AnText", true,
                           YAMD_AN_TOOL_TEXT, cur_tool, false, CUI_TONE_ACCENT)) {
        if (shell->enlarge_text_editing) shell_enlarge_commit_text(shell);
        yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_TEXT);
    }
    if (shell_enlarge_tbtn(ctx, CUI_ICON_CIRCLE_X, YAMD_T("Eraser"), "E", "AnEraser", true,
                           YAMD_AN_TOOL_ERASER, cur_tool, false, CUI_TONE_ACCENT))
        yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_ERASER);
    cui_toolbar_group_end(ctx);

    cui_toolbar_group_begin(ctx);
    {
        cui_color presets[8];
        cui_color_picker_opts cpo;
        int k;
        for (k = 0; k < 8; k++) presets[k] = yamd_an_palette_color(k);
        shell->enlarge_color_picker_id = cui_make_id(ctx, "AnColor");
        memset(&cpo, 0, sizeof cpo);
        cpo.tooltip = YAMD_T("Annotation color");
        cpo.placement = CUI_PLACE_BOTTOM;
        cpo.presets = presets;
        cpo.preset_count = 8;
        (void)cui_toolbar_color_picker_ex(ctx, "AnColor", &shell->enlarge_color, &cpo);
    }
    if (shell_enlarge_tbtn(ctx, CUI_ICON_SLIDERS_HORIZONTAL, width_tip, NULL, "AnWidth", false,
                           0, cur_tool, false, CUI_TONE_NEUTRAL)) {
        shell->enlarge_width_idx = (shell->enlarge_width_idx + 1) % 3;
    }
    cui_toolbar_group_end(ctx);

    cui_toolbar_group_begin(ctx);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_UNDO_2, YAMD_T("Undo"), "Ctrl Z", "AnUndo", false, 0,
                           cur_tool, !can_undo, CUI_TONE_NEUTRAL)) {
        if (shell->enlarge_an) yamd_an_doc_undo(shell->enlarge_an);
        shell->enlarge_selected_id = 0;
    }
    if (shell_enlarge_tbtn(ctx, CUI_ICON_REDO_2, YAMD_T("Redo"), "Ctrl Y", "AnRedo", false, 0,
                           cur_tool, !can_redo, CUI_TONE_NEUTRAL)) {
        if (shell->enlarge_an) yamd_an_doc_redo(shell->enlarge_an);
        shell->enlarge_selected_id = 0;
    }
    if (shell_enlarge_tbtn(ctx, CUI_ICON_TRASH_2, YAMD_T("Clear all annotations"), NULL, "AnClear",
                           false, 0, cur_tool, !has_items, CUI_TONE_DANGER)) {
        if (shell->enlarge_an) yamd_an_doc_clear(shell->enlarge_an);
        shell->enlarge_selected_id = 0;
    }
    cui_toolbar_group_end(ctx);

    cui_toolbar_group_begin(ctx);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_ZAP, YAMD_T("Laser pointer"), "L", "AnLaser", true,
                           YAMD_AN_TOOL_LASER, cur_tool, false, CUI_TONE_ACCENT))
        yamd_shell_enlarge_set_tool(shell, YAMD_AN_TOOL_LASER);
    if (shell_enlarge_tbtn(ctx, CUI_ICON_DOWNLOAD, YAMD_T("Export annotated PNG"), NULL,
                           "AnExportPng", false, 0, cur_tool, false, CUI_TONE_NEUTRAL)) {
        shell->enlarge_png_picker_open = true;
        shell_enlarge_close_color_pop(shell, ctx);
    }
    {
        cui_tool_opts to;
        memset(&to, 0, sizeof to);
        to.tooltip = YAMD_T("Presentation mode");
        to.shortcut = "F11";
        to.toggle = &present_toggle;
        to.tone = CUI_TONE_ACCENT;
        to.id = "AnPresent";
        if (cui_toolbar_button_ex(ctx, present_eff ? CUI_ICON_MINIMIZE_2 : CUI_ICON_MAXIMIZE_2, &to)) {
            shell_enlarge_request_present(shell, !present_eff);
        }
    }
    if (shell_enlarge_tbtn(ctx, CUI_ICON_X, YAMD_T("Close"), "Esc", "AnClose", false, 0, cur_tool,
                           false, CUI_TONE_NEUTRAL)) {
        yamd_shell_enlarge_close(shell);
    }
    cui_toolbar_group_end(ctx);

    cui_toolbar_end(ctx);
    cui_box_end(ctx);
    if (!shell->enlarge_open) return;
    r = cui_get_rect(ctx, tb_id);
    if (r.w > 0.0f && r.h > 0.0f) {
        shell->enlarge_toolbar_rect[0] = r.x;
        shell->enlarge_toolbar_rect[1] = r.y;
        shell->enlarge_toolbar_rect[2] = r.w;
        shell->enlarge_toolbar_rect[3] = r.h;
    }
    /* Mirror CUI's native color picker popup state for gesture shielding and
     * presentation toolbar keep-alive. */
    shell->enlarge_color_pop = cui_color_picker_is_open(ctx, shell->enlarge_color_picker_id);
    if (shell->enlarge_color_pop && shell->enlarge_color_picker_id) {
        cui_rect pr = { 0, 0, 0, 0 };
        if (cui_color_picker_panel_rect(ctx, shell->enlarge_color_picker_id, &pr) && pr.w > 0.0f) {
            shell->enlarge_color_pop_rect[0] = pr.x;
            shell->enlarge_color_pop_rect[1] = pr.y;
            shell->enlarge_color_pop_rect[2] = pr.w;
            shell->enlarge_color_pop_rect[3] = pr.h;
        } else {
            memset(shell->enlarge_color_pop_rect, 0, sizeof shell->enlarge_color_pop_rect);
        }
    } else {
        memset(shell->enlarge_color_pop_rect, 0, sizeof shell->enlarge_color_pop_rect);
    }
}

static void shell_enlarge_text_overlay_build(yamd_shell *shell, cui_ctx *ctx, cui_rect panel_prev) {
    cui_box card;
    cui_input_opts io;
    cui_overlay_opts oo;
    float sx = shell->enlarge_an_overlay.view_rect[0] + 40.0f;
    float sy = shell->enlarge_an_overlay.view_rect[1] + 40.0f;
    float vx = shell->enlarge_an_overlay.view_rect[0], vy = shell->enlarge_an_overlay.view_rect[1];
    float vw = shell->enlarge_an_overlay.view_rect[2], vh = shell->enlarge_an_overlay.view_rect[3];
    const float tw = 280.0f, th = 108.0f;
    float fx, fy, pox, poy;
    if (!shell->enlarge_text_editing || shell->enlarge_view_snap_frames > 0) {
        memset(shell->enlarge_text_box_screen, 0, sizeof shell->enlarge_text_box_screen);
        return;
    }
    if (shell->enlarge_an_overlay.image_rect[2] > 0.0f) {
        yamd_an_to_screen((cui_rect){ shell->enlarge_an_overlay.image_rect[0],
                                      shell->enlarge_an_overlay.image_rect[1],
                                      shell->enlarge_an_overlay.image_rect[2],
                                      shell->enlarge_an_overlay.image_rect[3] },
                          (float)shell->enlarge_img_w, (float)shell->enlarge_img_h,
                          shell->enlarge_text_lx, shell->enlarge_text_ly, &sx, &sy);
    }
    if (vw > tw + 16.0f) {
        if (sx > vx + vw - tw - 8.0f) sx = vx + vw - tw - 8.0f;
        if (sx < vx + 8.0f) sx = vx + 8.0f;
    }
    if (vh > th + 16.0f) {
        if (sy > vy + vh - th - 8.0f) sy = vy + vh - th - 8.0f;
        if (sy < vy + 8.0f) sy = vy + 8.0f;
    }
    pox = shell->enlarge_present ? 0.0f : panel_prev.x;
    poy = shell->enlarge_present ? 0.0f : panel_prev.y;
    fx = panel_prev.w > 0.0f || shell->enlarge_present ? sx - pox : sx;
    fy = panel_prev.h > 0.0f || shell->enlarge_present ? sy - poy : sy;

    memset(&oo, 0, sizeof oo);
    oo.transparent = false;
    cui_overlay_begin(ctx, "enlarge-text-overlay", fx, fy, tw, th, &oo);
    memset(&card, 0, sizeof card);
    card.dir = CUI_COLUMN;
    card.width = CUI_FILL;
    card.height = CUI_FILL;
    card.pad = 8.0f;
    card.bg = CUI_COLOR_SURFACE;
    card.border = 1.0f;
    card.border_color = CUI_COLOR_ACCENT;
    card.radius = 8.0f;
    cui_box_begin(ctx, &card);
    memset(&io, 0, sizeof io);
    io.placeholder = YAMD_T("Enter annotation text");
    io.autofocus = shell->enlarge_text_focus_request;
    io.width = CUI_FILL;
    io.height = 90.0f;
    (void)cui_textarea_ex(ctx, "enlarge-an-text", shell->enlarge_text_buf,
                          sizeof shell->enlarge_text_buf, &io);
    shell->enlarge_text_focus_request = false;
    cui_box_end(ctx);
    cui_overlay_end(ctx);

    shell->enlarge_text_box_screen[0] = panel_prev.w > 0.0f || shell->enlarge_present ? pox + fx : sx;
    shell->enlarge_text_box_screen[1] = panel_prev.h > 0.0f || shell->enlarge_present ? poy + fy : sy;
    shell->enlarge_text_box_screen[2] = tw;
    shell->enlarge_text_box_screen[3] = th;
}

static void shell_enlarge_export_msg_build(yamd_shell *shell, cui_ctx *ctx, cui_rect panel_prev) {
    float vx = shell->enlarge_an_overlay.view_rect[0], vy = shell->enlarge_an_overlay.view_rect[1];
    float vw = shell->enlarge_an_overlay.view_rect[2], vh = shell->enlarge_an_overlay.view_rect[3];
    float ow, sx, sy, fx, fy, pox, poy;
    cui_overlay_opts oo;
    cui_box card;
    if (shell->enlarge_export_msg_frames <= 0 || !shell->enlarge_export_msg[0] || vw < 80.0f ||
        shell->enlarge_view_snap_frames > 0) return;
    ow = vw - 210.0f;
    if (ow < 200.0f) ow = 200.0f;
    if (ow > 480.0f) ow = 480.0f;
    if (ow > vw - 24.0f) ow = vw - 24.0f;
    sx = vx + 12.0f;
    sy = vy + vh - 50.0f;
    pox = shell->enlarge_present ? 0.0f : panel_prev.x;
    poy = shell->enlarge_present ? 0.0f : panel_prev.y;
    fx = panel_prev.w > 0.0f || shell->enlarge_present ? sx - pox : sx;
    fy = panel_prev.h > 0.0f || shell->enlarge_present ? sy - poy : sy;

    memset(&oo, 0, sizeof oo);
    oo.transparent = false;
    cui_overlay_begin(ctx, "enlarge-export-msg", fx, fy, ow, 34.0f, &oo);
    memset(&card, 0, sizeof card);
    card.dir = CUI_ROW;
    card.width = CUI_FILL;
    card.height = CUI_FILL;
    card.pad_x = 12.0f;
    card.align = CUI_ALIGN_CENTER;
    card.bg = CUI_COLOR_SURFACE_RAISED;
    card.border = 1.0f;
    card.border_color = CUI_COLOR_BORDER;
    card.radius = 17.0f;
    cui_box_begin(ctx, &card);
    cui_label(ctx, shell->enlarge_export_msg);
    cui_box_end(ctx);
    cui_overlay_end(ctx);
}

typedef struct shell_enlarge_header_ctx {
    yamd_shell *shell;
    float wrap_w;
} shell_enlarge_header_ctx;

static void shell_enlarge_header_toolbar(cui_ctx *ctx, void *user) {
    shell_enlarge_header_ctx *hctx = (shell_enlarge_header_ctx *)user;
    shell_enlarge_build_toolbar(hctx->shell, NULL, ctx, hctx->wrap_w);
}

static void build_enlarge_dialog(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    shell_enlarge_header_ctx hctx;
    cui_dialog_opts opts;
    cui_image_viewer_opts vo;
    cui_image_view iv;
    yamd_an_overlay *ov = &shell->enlarge_an_overlay;
    cui_vec2 vps, mp;
    cui_rect panel_prev;
    float vw, avail_h, ow, fx, fy, panel_w, view_w;
    bool present, show_tb;
    cui_overlay_opts oo;

    if (!shell->enlarge_open) return;
    shell->enlarge_ui_ptr = ui;
    yamd_ui_set_ime_enabled(ui, (shell->enlarge_text_editing || shell->enlarge_png_picker_open) ? 1 : 0);
    if (!shell->enlarge_hook_installed) {
        yamd_ui_set_modal_key_hook(ui, shell_enlarge_modal_key, shell);
        shell->enlarge_hook_installed = true;
    }

    if (shell->enlarge_dirty || shell->enlarge_tex == YAMD_UI_IMAGE_NONE) {
        (void)shell_enlarge_build_texture(shell, ui);
        shell->enlarge_dirty = 0;
    }

    shell_enlarge_attach_cache(shell, frame);
    shell_enlarge_process_pending(shell, ctx, ui);
    /* Headless contexts have no cui_app pre_frame hook: flush synchronously here
     * before reading vps/present so both always switch in one frame. */
    if (shell->enlarge_present_req && !shell->enlarge_pre_frame_active)
        shell_enlarge_apply_present(shell, ui, shell->enlarge_present_target);
    if (!shell->enlarge_open) return;
    shell_enlarge_gestures(shell, ctx);
    if (!shell->enlarge_open) return;

    present = shell->enlarge_present;
    vps = cui_viewport_size(ctx);
    vw = vps.x - 120.0f;
    if (vw > 1360.0f) vw = 1360.0f;
    if (vw < 320.0f) vw = 320.0f;
    avail_h = vps.y - 280.0f;
    if (avail_h < 180.0f) avail_h = 180.0f;
    if (avail_h > 760.0f) avail_h = 760.0f;
    if (shell->enlarge_export_msg_frames > 0) shell->enlarge_export_msg_frames--;

    memset(&opts, 0, sizeof opts);
    opts.width = vw + 40.0f;
    opts.persistent = true;
    opts.borderless = present;
    opts.no_close_button = present;
    hctx.shell = shell;
    hctx.wrap_w = 0.0f;
    if (!present) {
        /* The annotation toolbar lives centred inside the dialog header instead
         * of on its own row below it, saving a full row of vertical chrome. On
         * narrow dialogs reserve equal wings for title and close button and let
         * extra tools go into the toolbar's own overflow menu. */
        float header_inner = opts.width - 50.0f;
        hctx.wrap_w = header_inner - 2.0f * 118.0f - 24.0f;
        if (hctx.wrap_w > 640.0f) hctx.wrap_w = 640.0f;
        if (hctx.wrap_w < 360.0f) hctx.wrap_w = 360.0f;
        opts.header_center = shell_enlarge_header_toolbar;
        opts.header_center_user = &hctx;
    }

    panel_prev = cui_get_rect(ctx, (cui_make_id(ctx, YAMD_T("View Enlarged")) ^ 0xD1A106u) ^ 0x9A4Eu);
    if (!cui_dialog_begin(ctx, YAMD_T("View Enlarged"), &shell->enlarge_open, &opts)) {
        if (!shell->enlarge_open) shell_enlarge_free_texture(shell);
        return;
    }
    if (!shell->enlarge_open) {
        yamd_shell_enlarge_close(shell);
        cui_dialog_end(ctx);
        return;
    }

    if (present) {
        mp = cui_mouse_pos(ctx);
        if ((mp.y >= 0.0f && mp.y < 64.0f) ||
            shell_enlarge_rect_has(shell->enlarge_toolbar_rect, mp.x, mp.y) ||
            shell->enlarge_color_pop || shell->enlarge_text_editing) {
            shell->enlarge_present_toolbar_idle = 0;
        } else if (shell->enlarge_present_toolbar_idle < 120) {
            shell->enlarge_present_toolbar_idle++;
        }
        show_tb = shell->enlarge_present_toolbar_idle < 120;
        if (show_tb) {
            ow = vps.x - 24.0f;
            if (ow > 720.0f) ow = 720.0f;
            fx = (vps.x - ow) * 0.5f;
            fy = 12.0f;
            memset(&oo, 0, sizeof oo);
            oo.transparent = true;
            cui_overlay_begin(ctx, "enlarge-toolbar-float", fx, fy, ow, 64.0f, &oo);
            shell_enlarge_build_toolbar(shell, ui, ctx, 0.0f);
            cui_overlay_end(ctx);
        } else {
            shell->enlarge_toolbar_rect[0] = shell->enlarge_toolbar_rect[1] = 0.0f;
            shell->enlarge_toolbar_rect[2] = shell->enlarge_toolbar_rect[3] = 0.0f;
        }
    }
    if (!shell->enlarge_open) {
        yamd_shell_enlarge_close(shell);
        cui_dialog_end(ctx);
        return;
    }

    if (shell->enlarge_tex != YAMD_UI_IMAGE_NONE && shell->enlarge_img_w > 0 &&
        shell->enlarge_img_h > 0) {
        iv.zoom = shell->enlarge_zoom;
        iv.cx = shell->enlarge_cx;
        iv.cy = shell->enlarge_cy;
        panel_w = opts.width < vps.x - 32.0f ? opts.width : vps.x - 32.0f;
        view_w = present ? vps.x : panel_w - 48.0f;
        if (view_w < 40.0f) view_w = 40.0f;
        memset(&vo, 0, sizeof vo);
        vo.width = CUI_PX(view_w);
        vo.height = CUI_PX(present ? vps.y : avail_h);
        vo.max_zoom = 16.0f;
        vo.checkerboard = shell->enlarge_kind == YAMD_ENLARGE_IMAGE;
        vo.no_pan = true;
        vo.no_keys = true;
        vo.snap_view = shell->enlarge_view_snap_frames > 0;
        vo.pan_snap = shell->enlarge_manual_pan || vo.snap_view;
        vo.overlay = yamd_an_viewer_overlay;
        vo.overlay_user = ov;

        ov->doc = shell->enlarge_an;
        ov->logical_w = (float)shell->enlarge_img_w;
        ov->logical_h = (float)shell->enlarge_img_h;
        ov->selected_id = shell->enlarge_tool == YAMD_AN_TOOL_SELECT ? shell->enlarge_selected_id : 0;
        ov->erase_hover_id = shell->enlarge_tool == YAMD_AN_TOOL_ERASER ? shell->enlarge_erase_hover_id : 0;
        ov->tool = shell->enlarge_tool;
        ov->drafting = shell->enlarge_drafting;
        ov->draft_x0 = shell->enlarge_shape_x0;
        ov->draft_y0 = shell->enlarge_shape_y0;
        ov->draft_x1 = shell->enlarge_shape_x1;
        ov->draft_y1 = shell->enlarge_shape_y1;
        ov->draft_pts = shell->enlarge_draft_pts;
        ov->draft_n = shell->enlarge_draft_n;
        ov->style_r = shell->enlarge_color.r;
        ov->style_g = shell->enlarge_color.g;
        ov->style_b = shell->enlarge_color.b;
        ov->style_width = yamd_an_width_step(shell->enlarge_width_idx);
        ov->style_highlighter = shell->enlarge_tool == YAMD_AN_TOOL_HIGHLIGHTER;

        (void)cui_image_viewer_ex(ctx, "enlarge-viewer", (cui_texture)shell->enlarge_tex,
                                  shell->enlarge_img_w, shell->enlarge_img_h, &iv, &vo);
        shell->enlarge_zoom = iv.zoom;
        shell->enlarge_cx = iv.cx;
        shell->enlarge_cy = iv.cy;
    } else {
        cui_label(ctx, YAMD_T("Preview is not available for this item"));
    }

    shell_enlarge_text_overlay_build(shell, ctx, panel_prev);
    shell_enlarge_export_msg_build(shell, ctx, panel_prev);
    cui_dialog_end(ctx);
    if (shell->enlarge_view_snap_frames > 0) shell->enlarge_view_snap_frames--;
}

/* Small icon-only zoom button in the top-right corner of a hovered image. The
 * button sits inside the image rect so moving the pointer onto it keeps the
 * hover alive without extra bridge state. */
static void build_image_enlarge_button(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_vec2 mp = cui_mouse_pos(ctx);
    double lx, ly, doc_y, il = 0.0, it = 0.0, iw = 0.0, ih = 0.0, bx, by;
    size_t ss = 0, se = 0;
    int hit = 0;
    const double bw = 30.0, bh = 30.0;
    char oid[64];
    cui_overlay_opts oo;
    cui_box card;
    cui_button_opts cb;

    shell->enlarge_img_btn_shown = 0;
    if (!shell->render || shell->canvas_w <= 0.0f || shell->canvas_h <= 0.0f) return;
    if (yamd_shell_modal_open(shell) || shell_picker_open(shell)) return;

    lx = (double)mp.x - (double)shell->canvas_x;
    ly = (double)mp.y - (double)shell->canvas_y;
    doc_y = ly + yamd_doc_view_scroll_y(&shell->view);
    if (lx >= 0.0 && ly >= 0.0 && lx <= (double)shell->canvas_w &&
        ly <= (double)shell->canvas_h &&
        yamd_doc_view_image_at(&shell->view, lx, doc_y, &il, &it, &iw, &ih, &ss, &se))
        hit = 1;
    if (hit) {
        bx = (double)shell->canvas_x + il + iw - 40.0;
        by = (double)shell->canvas_y + it + 8.0;
        if (by < (double)shell->canvas_y + 4.0) by = (double)shell->canvas_y + 4.0;
        if (bx < (double)shell->canvas_x + 4.0) bx = (double)shell->canvas_x + 4.0;
        shell->enlarge_img_src_start = ss;
        shell->enlarge_img_src_end = se;
    } else if (shell->enlarge_img_btn_rect[2] > 0.0f) {
        bx = (double)shell->enlarge_img_btn_rect[0];
        by = (double)shell->enlarge_img_btn_rect[1];
        if (!(mp.x >= bx && mp.x <= bx + bw && mp.y >= by && mp.y <= by + bh)) return;
    } else {
        return;
    }

    snprintf(oid, sizeof oid, "image-enlarge-btn");
    memset(&oo, 0, sizeof oo);
    cui_overlay_begin(ctx, oid, (float)bx, (float)by, (float)bw, (float)bh, &oo);
    cui_push_id(ctx, oid);
    memset(&card, 0, sizeof card);
    card.id = oid;
    card.dir = CUI_ROW;
    card.bg = CUI_COLOR_SURFACE;
    card.border = 1.0f;
    card.border_color = CUI_COLOR_BORDER;
    card.radius = 7.0f;
    card.width = CUI_FILL;
    card.height = CUI_FILL;
    card.align = CUI_ALIGN_CENTER;
    card.justify = CUI_JUSTIFY_CENTER;
    cui_box_begin(ctx, &card);
    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    cb.variant = CUI_BUTTON_GHOST;
    cb.tooltip = YAMD_T("View Enlarged");
    if (cui_icon_button_id_ex(ctx, "EnlargeImageBtn", CUI_ICON_MAXIMIZE_2, &cb)) {
        yamd_shell_enlarge_open(shell, YAMD_ENLARGE_IMAGE, -1,
                                shell->enlarge_img_src_start, shell->enlarge_img_src_end);
    }
    cui_box_end(ctx);
    cui_pop_id(ctx);
    cui_overlay_end(ctx);
    shell->enlarge_img_btn_shown = 1;
    shell->enlarge_img_btn_rect[0] = (float)bx;
    shell->enlarge_img_btn_rect[1] = (float)by;
    shell->enlarge_img_btn_rect[2] = (float)bw;
    shell->enlarge_img_btn_rect[3] = (float)bh;
}

/* Zoom button next to the table's hover toolbar so it inherits the toolbar's
 * visibility, bridge and placement logic without changing toolbar geometry. */
static void build_table_enlarge_button(yamd_shell *shell, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    double bx, by, bw = 32.0, bh = 32.0;
    double left = 0.0, top = 0.0, w = 0.0, h = 0.0;
    double cx_mid, doc_mid, scroll_y;
    int tindex = -1, row = 0, col = 0;
    char oid[64];
    cui_overlay_opts oo;
    cui_box card;
    cui_button_opts cb;

    shell->enlarge_tbl_btn_shown = 0;
    if (!shell->render || !shell->table_toolbar_shown || shell->table_toolbar_overflow_open)
        return;
    if (shell_table_modal(shell) || shell_picker_open(shell)) return;

    bx = shell->table_toolbar_x + shell->table_toolbar_w + 8.0;
    if (bx + bw > (double)shell->canvas_x + (double)shell->canvas_w - 4.0)
        bx = shell->table_toolbar_x - 8.0 - bw;
    by = shell->table_toolbar_y + (shell->table_toolbar_h - bh) * 0.5;
    if (bx < (double)shell->canvas_x + 4.0 || by < (double)shell->canvas_y + 2.0) return;

    scroll_y = yamd_doc_view_scroll_y(&shell->view);
    cx_mid = shell->table_hover_x + shell->table_hover_w * 0.5 - (double)shell->canvas_x;
    doc_mid = shell->table_hover_y - (double)shell->canvas_y + scroll_y +
              shell->table_hover_h * 0.25;
    if (!yamd_doc_view_table_hit(&shell->view, cx_mid, doc_mid, &tindex, &row, &col, &left,
                                 &top, &w, &h))
        return;

    snprintf(oid, sizeof oid, "table-enlarge-btn");
    memset(&oo, 0, sizeof oo);
    cui_overlay_begin(ctx, oid, (float)bx, (float)by, (float)bw, (float)bh, &oo);
    cui_push_id(ctx, oid);
    memset(&card, 0, sizeof card);
    card.id = oid;
    card.dir = CUI_ROW;
    card.bg = CUI_COLOR_SURFACE;
    card.border = 1.0f;
    card.border_color = CUI_COLOR_BORDER;
    card.radius = 7.0f;
    card.width = CUI_FILL;
    card.height = CUI_FILL;
    card.align = CUI_ALIGN_CENTER;
    card.justify = CUI_JUSTIFY_CENTER;
    cui_box_begin(ctx, &card);
    memset(&cb, 0, sizeof cb);
    cb.size = CUI_SIZE_SM;
    cb.variant = CUI_BUTTON_GHOST;
    cb.tooltip = YAMD_T("View Enlarged");
    if (cui_icon_button_id_ex(ctx, "EnlargeTableBtn", CUI_ICON_MAXIMIZE_2, &cb)) {
        yamd_shell_enlarge_open(shell, YAMD_ENLARGE_TABLE, tindex, 0, 0);
    }
    cui_box_end(ctx);
    cui_pop_id(ctx);
    cui_overlay_end(ctx);
    shell->enlarge_tbl_btn_shown = 1;
    shell->enlarge_tbl_btn_rect[0] = (float)bx;
    shell->enlarge_tbl_btn_rect[1] = (float)by;
    shell->enlarge_tbl_btn_rect[2] = (float)bw;
    shell->enlarge_tbl_btn_rect[3] = (float)bh;
}

/* Per-diagram buttons at the top-right of each preview:
 * - every diagram gets "View Enlarged" (放大查看), which opens a faithful
 *   zoomable preview modal (sequence diagrams included, with lifelines and
 *   vertical message order intact);
 * - flowcharts additionally get the interactive node-board button to their
 *   left. Sequence diagrams no longer enter the node board, whose one-row
 *   card layout would squeeze all actors onto a single line. */
static void build_diagram_board_buttons(yamd_shell *shell, yamd_ui *ui,
                                        const yamd_shell_frame *frame) {
    yamd_doc_view_diagram_preview previews[16];
    cui_ctx *ctx = yamd_ui_ctx(ui);
    int n, i;
    const double bw = 156.0, bh = 30.0;
    double scroll_y, cx0, cy0, cw, ch;
    (void)frame;

    shell->diagram_board_btn_count = 0;
    shell->enlarge_diag_btn_count = 0;
    if (!shell->render || shell->canvas_w <= 0.0f || shell->canvas_h <= 0.0f) return;
    if (yamd_shell_modal_open(shell) || shell->open_picker_open ||
        shell->image_picker_open || shell->export_picker_open ||
        shell->quick_open_open || shell->preferences_open)
        return;
    n = yamd_doc_view_diagram_previews(&shell->view, previews, 16);
    if (n <= 0) return;
    scroll_y = yamd_doc_view_scroll_y(&shell->view);
    cx0 = (double)shell->canvas_x;
    cy0 = (double)shell->canvas_y;
    cw = (double)shell->canvas_w;
    ch = (double)shell->canvas_h;
    for (i = 0; i < n; i++) {
        double zbx, bx, by, zw = 104.0;
        char oid[64], zoid[64];
        cui_overlay_opts oo;
        cui_box card;
        cui_button_opts cb;
        int is_seq = yamd_doc_view_diagram_is_sequence(&shell->view, previews[i].index);
        by = cy0 + previews[i].top - scroll_y + 6.0;
        /* Keep buttons inside the visible canvas band even when only part of
         * a tall diagram is on screen. */
        if (by < cy0 + 2.0 || by + bh > cy0 + ch - 2.0) continue;
        zbx = cx0 + previews[i].left + previews[i].width - zw - 8.0;
        if (zbx < cx0 + 2.0) zbx = cx0 + 2.0;
        if (zbx + zw > cx0 + cw - 2.0) zbx = cx0 + cw - 2.0 - zw;

        bx = zbx - 8.0 - bw;
        if (!is_seq && bx >= cx0 + 2.0) {
            snprintf(oid, sizeof oid, "diagram-board-btn-%d-%zu",
                     previews[i].index, previews[i].src_start);
            memset(&oo, 0, sizeof oo);
            cui_overlay_begin(ctx, oid, (float)bx, (float)by, (float)bw, (float)bh, &oo);
            cui_push_id(ctx, oid);
            memset(&card, 0, sizeof card);
            card.id = oid;
            card.dir = CUI_ROW;
            card.bg = CUI_COLOR_SURFACE;
            card.border = 1.0f;
            card.border_color = CUI_COLOR_BORDER;
            card.radius = 8.0f;
            card.width = CUI_FILL;
            card.height = CUI_FILL;
            card.align = CUI_ALIGN_CENTER;
            cui_box_begin(ctx, &card);
            memset(&cb, 0, sizeof cb);
            cb.variant = CUI_BUTTON_SECONDARY;
            cb.size = CUI_SIZE_SM;
            cb.icon = CUI_ICON_LAYERS;
            cb.height = CUI_PX(24.0);
            cb.full_width = true;
            cb.tooltip = YAMD_T("Open Diagram in Board");
            if (cui_button_ex(ctx, YAMD_T("Open Diagram in Board"), &cb)) {
                shell->diagram_board_target_offset = previews[i].src_start;
                shell->diagram_board_target_valid = 1;
                shell->press_active = 0;
                shell->press_moved = 0;
                shell->click_pending = 0;
                shell->toolbar_cmd = YAMD_CMD_DIAGRAM_BOARD;
            }
            cui_box_end(ctx);
            cui_pop_id(ctx);
            cui_overlay_end(ctx);
            if (shell->diagram_board_btn_count < 16) {
                int k = shell->diagram_board_btn_count++;
                shell->diagram_board_btn_rects[k][0] = (float)bx;
                shell->diagram_board_btn_rects[k][1] = (float)by;
                shell->diagram_board_btn_rects[k][2] = (float)bw;
                shell->diagram_board_btn_rects[k][3] = (float)bh;
            }
        }

        snprintf(zoid, sizeof zoid, "diagram-enlarge-btn-%d-%zu",
                 previews[i].index, previews[i].src_start);
        memset(&oo, 0, sizeof oo);
        cui_overlay_begin(ctx, zoid, (float)zbx, (float)by, (float)zw, (float)bh, &oo);
        cui_push_id(ctx, zoid);
        memset(&card, 0, sizeof card);
        card.id = zoid;
        card.dir = CUI_ROW;
        card.bg = CUI_COLOR_SURFACE;
        card.border = 1.0f;
        card.border_color = CUI_COLOR_BORDER;
        card.radius = 8.0f;
        card.width = CUI_FILL;
        card.height = CUI_FILL;
        card.align = CUI_ALIGN_CENTER;
        cui_box_begin(ctx, &card);
        memset(&cb, 0, sizeof cb);
        cb.variant = CUI_BUTTON_SECONDARY;
        cb.size = CUI_SIZE_SM;
        cb.icon = CUI_ICON_MAXIMIZE_2;
        cb.height = CUI_PX(24.0);
        cb.full_width = true;
        cb.tooltip = YAMD_T("View Enlarged");
        if (cui_button_ex(ctx, YAMD_T("View Enlarged"), &cb)) {
            yamd_shell_enlarge_open(shell, YAMD_ENLARGE_DIAGRAM, previews[i].index, 0, 0);
        }
        cui_box_end(ctx);
        cui_pop_id(ctx);
        cui_overlay_end(ctx);
        if (shell->enlarge_diag_btn_count < 16) {
            int k = shell->enlarge_diag_btn_count++;
            shell->enlarge_diag_btn_rects[k][0] = (float)zbx;
            shell->enlarge_diag_btn_rects[k][1] = (float)by;
            shell->enlarge_diag_btn_rects[k][2] = (float)zw;
            shell->enlarge_diag_btn_rects[k][3] = (float)bh;
        }
    }
}

/* Caret blink (docs/03 §3.3): a half-second on/off cycle driven by CUI's frame
 * clock. Activity resets the cycle to its visible half; when idle a wakeup is
 * scheduled at the next edge so the blink keeps going without polling every
 * frame. */
#define SHELL_CARET_BLINK_HALF 0.53
static void shell_caret_blink_step(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    double now = cui_time(ctx);
    double scroll = shell->render ? yamd_doc_view_scroll_y(&shell->view)
                                  : (double)shell->editor.scroll_y;
    size_t len = doc ? doc->len : 0;
    size_t caret = doc ? doc->caret : 0;
    size_t anchor = doc ? doc->anchor : 0;
    int active = cui_mouse_clicked(ctx, CUI_MOUSE_LEFT) ||
                 cui_mouse_clicked(ctx, CUI_MOUSE_RIGHT) ||
                 cui_mouse_clicked(ctx, CUI_MOUSE_MIDDLE);
    double elapsed, rem;

    if (!shell->caret_blink_ready || active || shell->caret_blink_doc != doc ||
        shell->caret_blink_caret != caret || shell->caret_blink_anchor != anchor ||
        shell->caret_blink_len != len || shell->caret_blink_mode != shell->render ||
        shell->caret_blink_scroll != scroll) {
        shell->caret_blink_epoch = now;
        shell->caret_blink_on = 1;
        shell->caret_blink_ready = 1;
        shell->caret_blink_doc = doc;
        shell->caret_blink_caret = caret;
        shell->caret_blink_anchor = anchor;
        shell->caret_blink_len = len;
        shell->caret_blink_mode = shell->render;
        shell->caret_blink_scroll = scroll;
    } else {
        long phase;
        elapsed = now - shell->caret_blink_epoch;
        if (elapsed < 0.0) elapsed = 0.0;
        phase = (long)floor(elapsed / SHELL_CARET_BLINK_HALF);
        shell->caret_blink_on = (phase % 2 == 0) ? 1 : 0;
    }
    elapsed = now - shell->caret_blink_epoch;
    if (elapsed < 0.0) elapsed = 0.0;
    rem = SHELL_CARET_BLINK_HALF - fmod(elapsed, SHELL_CARET_BLINK_HALF);
    if (rem < 0.02) rem = SHELL_CARET_BLINK_HALF;
    cui_request_wakeup(ctx, (float)rem);
}

yamd_shell_command yamd_shell_build(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    const yamd_shell_sidebar *sb = frame->sidebar;
    yamd_shell_command chosen;
    yamd_canvas_paint_user paint_user;
    cui_canvas_opts canvas_opts;
    cui_canvas_result canvas;
    cui_vec2 viewport = cui_viewport_size(ctx);
    uint32_t canvas_id;
    int show_sidebar = sb && sb->visible ? 1 : 0;
    int sidebar_overlay = show_sidebar && viewport.x < 900.0f;
    int sidebar_split = show_sidebar && !sidebar_overlay;

    shell->frames_built++;
    shell->frame_doc = frame->doc;
    shell->sidebar_visible = show_sidebar;
    shell->sidebar_panel = sb ? sb->panel : 0;
    shell->sidebar_panel_request = -1;
    shell->outline_jump_pending = 0;
    if (!(show_sidebar && sb && sb->panel == YAMD_SIDEBAR_OUTLINE)) {
        shell->outline_drag_press = -1;
        shell->outline_drag_from = -1;
        shell->outline_drag_active = 0;
    }
    shell->file_open_pending = 0;
    shell->file_open_has_offset = 0;
    /* A file dropped on the window (FR-IMG-001): CUI reports paths during the
     * frame and clears them at its end, so the first image path is remembered
     * here for the app to insert after the frame. */
    {
        int dn = cui_dropped_file_count(ctx);
        int di;
        for (di = 0; di < dn; di++) {
            const char *dp = cui_dropped_file(ctx, di);
            if (dp && yamd_image_path_is_image(dp)) {
                snprintf(shell->image_drop_path, sizeof shell->image_drop_path, "%s", dp);
                shell->image_drop_pending = 1;
                break;
            }
        }
    }
    /* Apply finished background search / quick-open jobs before building. */
    shell_tasks_poll(shell);
    /* The wheel goes into the queue before the canvas is built, so the route
     * sees the notch in the frame it landed in (TC-SHELL-010). */
    yamd_ui_take_wheel(ui);
    /* The window draws its own title bar: no system caption. The menu bar
     * shares that row and the window buttons follow it, as Typora does; the
     * document tabs stay underneath, so the file name is already on screen.
     * The bar's empty space and drag area move the window and double-click
     * maximizes it; hits on the menus stay client hits. */
    cui_title_bar_begin(ctx, "titlebar", NULL);
    chosen = build_menu_bar(shell, ui, frame->doc);
    cui_title_bar_end(ctx);
    build_tabs(shell, ui, frame);

    /* The rendered view follows the document and the theme. Syncing is a
     * revision comparison, so a frame that did not edit anything does no work
     * here. */
    if (shell->render) {
        (void)yamd_doc_view_sync(&shell->view, frame->doc);
        yamd_doc_view_set_theme(&shell->view, shell->dark ? YAMD_THEME_DARK : YAMD_THEME_LIGHT);
        /* The caret the paint will draw, and permission to bring it into the
         * viewport - once per movement, so a wheel notch is not undone. */
        shell->view.caret = frame->doc->caret;
        if (!yamd_doc_selection(frame->doc, &shell->view.sel_start, &shell->view.sel_end))
            shell->view.sel_start = shell->view.sel_end = 0;
        shell->view.match_spans = shell->find_open ? shell->find_matches : NULL;
        shell->view.match_count =
            shell->find_open && shell->find_match_count > 0 ? (size_t)shell->find_match_count : 0;
        shell->view.follow = 1;
    }

    shell_caret_blink_step(shell, ui, frame->doc);
    paint_user.shell = shell;
    paint_user.doc = frame->doc;
    /* The wide sidebar shares the row with the canvas through CUI's split: the
     * first pane is the sidebar, the divider reports the dragged ratio through
     * the app's borrowed pointer, and the canvas fills the second pane. */
    if (sidebar_split) {
        cui_split_opts split_opts;
        float *ratio = sb->ratio ? sb->ratio : &shell->sidebar_ratio_fallback;
        memset(&split_opts, 0, sizeof split_opts);
        split_opts.min_first = 160.0f;
        split_opts.min_second = 320.0f;
        cui_split_begin(ctx, "sidebar-split", ratio, &split_opts);
        build_sidebar_contents(shell, ui, sb, frame);
        cui_split_next(ctx);
    }
    /* Focusable with component input: the editor routes its own keys, as
     * docs/03 §3.3 says the editing canvas is built. */
    canvas_opts.focusable = true;
    canvas_opts.component_input = true;
    canvas = cui_canvas_ex(ctx, "editor", CUI_FILL, CUI_FILL, paint_document, &paint_user,
                           sizeof paint_user, &canvas_opts);
    if (sidebar_split) cui_split_end(ctx);
    /* The canvas takes the window's keys from here on: one queued event per
     * press, and the route decides whether it was the canvas's business
     * (docs/04 §4.3, TC-SHELL-009). */
    canvas_id = (uint32_t)cui_last_id(ctx);
    shell->canvas_id = canvas_id;
    update_table_hover(shell, frame->doc, ctx);
    /* A right click on the document opens the context menu for the block
     * under the pointer, generated from the command table. The menu has to be
     * entered right after the canvas so CUI anchors its popup there, and the
     * block kind is remembered while the popup stays open across frames. */
    {
        double rx = (double)canvas.mouse.x;
        double ry = (double)canvas.mouse.y;
        if (cui_mouse_clicked(ctx, CUI_MOUSE_RIGHT) && shell->canvas_w > 0.0f &&
            shell->canvas_h > 0.0f && rx >= 0.0 && ry >= 0.0 &&
            rx < (double)shell->canvas_w && ry < (double)shell->canvas_h) {
            size_t offset = 0;
            int hit;
            hit = shell->render
                          ? yamd_doc_view_hit(&shell->view, rx,
                                              ry + yamd_doc_view_scroll_y(&shell->view), &offset)
                          : yamd_editor_hit(&shell->editor, ctx, frame->doc, (float)rx, (float)ry,
                                            &offset);
            if (hit == 0) {
                size_t s = 0, e = 0;
                shell->context_offset = offset;
                shell->context_kind = shell_context_kind(frame->doc, offset);
                shell->spell_menu_hit = 0;
                shell->spell_menu_word[0] = '\0';
                if (shell->render) {
                    char sword[128];
                    size_t ss = 0, se = 0;
                    if (yamd_doc_view_misspelled_at(
                            &shell->view, rx, ry + yamd_doc_view_scroll_y(&shell->view), sword,
                            sizeof sword, &ss, &se) &&
                        sword[0]) {
                        snprintf(shell->spell_menu_word, sizeof shell->spell_menu_word, "%s",
                                 sword);
                        shell->spell_menu_start = ss;
                        shell->spell_menu_end = se;
                        shell->spell_menu_hit = 1;
                    }
                }
                /* Right clicking outside the selection moves the caret there;
                 * inside it the selection stays, so Copy/Cut act on it. */
                if (!yamd_doc_selection(frame->doc, &s, &e) || offset < s || offset > e) {
                    shell->click_offset = offset;
                    shell->click_anchor = offset;
                    shell->click_pending = 1;
                    shell->click_set_anchor = 1;
                }
            }
        }
        if (shell->context_kind != 0) {
            yamd_shell_command context_cmd = build_context_menu(shell, ui, frame->doc);
            shell->context_pick_active = 0;
            if (context_cmd != YAMD_CMD_NONE) {
                chosen = context_cmd;
                shell->context_pick_active = 1;
            }
        } else {
            shell->context_pick_active = 0;
        }
    }
    /* The table hover toolbar floats over the canvas once the canvas and its
     * right-click anchor are built. */
    build_table_heads(shell, ui, frame->doc);
    {
        /* Under the narrow sidebar overlay the document canvas spans the full
         * window and the sidebar paints over its left strip; pass the uncovered
         * visible rectangle so the toolbar centers and folds within it. */
        double vis_x = shell->canvas_x, vis_w = shell->canvas_w;
        if (sidebar_overlay && sb && shell->canvas_w > 0.0f) {
            double avail = (double)viewport.x - 1.0;
            double side_w = (sb->ratio ? *sb->ratio : (double)shell->sidebar_ratio_fallback) * avail;
            if (side_w < 160.0) side_w = 160.0;
            if (side_w > avail - 320.0) side_w = avail - 320.0;
            if (side_w < 0.0) side_w = 0.0;
            vis_x += side_w;
            vis_w -= side_w;
        }
        build_table_toolbar(shell, ui, frame->doc, vis_x, vis_w);
    }
    build_code_controls(shell, ui, frame);
    build_diagram_board_buttons(shell, ui, frame);
    build_image_enlarge_button(shell, ui);
    build_table_enlarge_button(shell, ui);
    build_find_bar(shell, ui);
    /* The narrow sidebar overlays the canvas after the canvas (and its
     * right-click popup anchor) so it paints and hit-tests above it. */
    if (sidebar_overlay)
        build_sidebar_overlay(shell, ui, sb, canvas_id, viewport.x, viewport.y, frame);
    /* The accelerators have to reach CUI's key state, so the capture is told
     * which keys are not the canvas's before it takes any. */
    yamd_ui_set_key_filter(ui, shell_wants_key, shell);
    yamd_ui_capture_keys(ui, canvas_id);
    /* On the first frame the canvas gets the keyboard without a click: a
     * document that is open should be typable, not "click here first". A later
     * frame leaves focus alone, so a click elsewhere is not undone. */
    if (shell->frames_built == 1) cui_request_component_focus(ctx, (cui_id)canvas_id);

    /* Table mouse gestures (FR-TBL-005/006): a press near a column boundary
     * starts a width drag; a press in a body row's left padding strip (or the
     * header row's top strip) arms a row (or column) reorder drag. While any
     * such gesture is active, and on its release frame, the caret's click
     * handling below is skipped so the release does not move the caret. */
    {
        int gesture_frame = shell_doc_scrollbar_input(shell, ctx);
        {
            /* FR-WYS-024 Alt+drag multi-caret (plan D6): the gesture owns the
             * mouse while active (including its release frame) and keeps the
             * normal press/click/caret machine quiet. */
            double amx = (double)canvas.mouse.x, amy = (double)canvas.mouse.y;
            int owned = 0;
            if (shell->alt_drag_active) {
                cui_vec2 mp = cui_mouse_pos(ctx);
                amx = (double)mp.x - (double)shell->canvas_x;
                amy = (double)mp.y - (double)shell->canvas_y;
            }
            if (shell->alt_drag_active || !gesture_frame)
                owned = shell_alt_drag_frame(shell, ctx, frame->doc, amx, amy,
                                             canvas.pressed ? 1 : 0);
            if (owned) {
                gesture_frame = 1;
                shell->click_pending = 0;
            }
        }
        if (shell->image_resize_active) {
            gesture_frame = 1;
            {
                double lx = (double)canvas.mouse.x, ly = (double)canvas.mouse.y;
                if (!cui_mouse_down(ctx, CUI_MOUSE_LEFT)) {
                    double sx = (shell->image_resize_corner & 1) ? 1.0 : -1.0;
                    double sy = (shell->image_resize_corner & 2) ? 1.0 : -1.0;
                    double dx = (lx - shell->image_resize_x0) * sx;
                    double dy = (ly - shell->image_resize_y0) * sy;
                    double w0 = shell->image_resize_w0, h0 = shell->image_resize_h0, scale;
                    if (w0 > 0.0 && h0 > 0.0) {
                        if (fabs(dx) / w0 >= fabs(dy) / h0) scale = (w0 + dx) / w0;
                        else scale = (h0 + dy) / h0;
                        if (scale < 0.02) scale = 0.02;
                        {
                            int nw = (int)(w0 * scale + 0.5), nh = (int)(h0 * scale + 0.5);
                            int sw = (int)(w0 + 0.5), sh = (int)(h0 + 0.5);
                            if (nw < 8) nw = 8;
                            if (nh < 8) nh = 8;
                            if (nw > 8192) nw = 8192;
                            if (nh > 8192) nh = 8192;
                            if (nw != sw || nh != sh) {
                                shell->image_resize_pending = 1;
                                shell->image_resize_pending_start = shell->image_resize_start;
                                shell->image_resize_pending_end = shell->image_resize_end;
                                shell->image_resize_pending_w = nw;
                                shell->image_resize_pending_h = nh;
                            }
                        }
                    }
                    shell->image_resize_active = 0;
                    shell->press_active = 0;
                    shell->press_moved = 0;
                    shell->have_click = 0;
                }
            }
        } else if (shell->table_resize_active) {
            gesture_frame = 1;
            shell->table_resize_x = (double)canvas.mouse.x;
            if (!cui_mouse_down(ctx, CUI_MOUSE_LEFT)) {
                double dx = shell->table_resize_x - shell->table_resize_x0;
                if (dx >= 0.5 || dx <= -0.5) {
                    shell->table_resize_pending = 1;
                    shell->table_resize_pending_start = shell->table_resize_start;
                    shell->table_resize_pending_col = shell->table_resize_col;
                    shell->table_resize_pending_dx = dx;
                    shell->table_resize_pending_width = shell->table_resize_width;
                }
                shell->table_resize_active = 0;
                shell->press_active = 0;
                shell->press_moved = 0;
                shell->have_click = 0;
            }
        } else if (shell->table_drag_armed) {
            int kind = shell->table_drag_armed;
            cui_vec2 mp = cui_mouse_pos(ctx);
            gesture_frame = 1;
            if (fabs((double)mp.x - shell->table_drag_x0) > 4.0 ||
                fabs((double)mp.y - shell->table_drag_y0) > 4.0)
                shell->table_drag_active = 1;
            if (shell->table_drag_active) {
                double lx = (double)mp.x - (double)shell->canvas_x;
                double ly = (double)mp.y - (double)shell->canvas_y;
                double doc_y = ly + yamd_doc_view_scroll_y(&shell->view);
                int bi = -1, row = -1, col = -1;
                double left = 0.0, top = 0.0, w = 0.0, h = 0.0;
                if (yamd_doc_view_table_hit(&shell->view, lx, doc_y, &bi, &row, &col, &left,
                                            &top, &w, &h) &&
                    bi == shell->table_drag_block) {
                    if (kind == 1 && row >= 1) shell->table_drag_target_row = row;
                    else if (kind == 2) shell->table_drag_target_col = col;
                }
            }
            if (!cui_mouse_down(ctx, CUI_MOUSE_LEFT)) {
                if (shell->table_drag_active) {
                    int from = kind == 1 ? shell->table_drag_from_row : shell->table_drag_from_col;
                    int to = kind == 1 ? shell->table_drag_target_row : shell->table_drag_target_col;
                    if (from != to) {
                        shell->table_op_pending = 1;
                        shell->table_op =
                            kind == 1 ? YAMD_TABLE_OP_MOVE_ROW : YAMD_TABLE_OP_MOVE_COL;
                        shell->table_op_start = shell->table_drag_start;
                        shell->table_op_a = kind == 1 ? from - 1 : from;
                        shell->table_op_b = kind == 1 ? to - 1 : to;
                        shell->table_op_row = 0;
                        shell->table_op_col = 0;
                    }
                }
                shell->table_drag_armed = 0;
                shell->table_drag_active = 0;
                shell->press_active = 0;
                shell->press_moved = 0;
                shell->have_click = 0;
            }
        } else if (shell->render && canvas.pressed && shell->canvas_w > 0.0f &&
                   shell->canvas_h > 0.0f && !yamd_doc_readonly(frame->doc) &&
                   !shell_slash_popup_contains(shell, shell->canvas_x + canvas.mouse.x,
                                               shell->canvas_y + canvas.mouse.y)) {
            double lx = (double)canvas.mouse.x, ly = (double)canvas.mouse.y;
            double doc_y = ly + yamd_doc_view_scroll_y(&shell->view);
            double il = 0.0, it = 0.0, iw = 0.0, ih = 0.0;
            size_t is = 0, ie = 0;
            if (yamd_doc_view_image_at(&shell->view, lx, doc_y, &il, &it, &iw, &ih, &is, &ie)) {
                /* Clicking a picture selects it; a press near a corner starts a
                 * resize drag (FR-IMG-005 / docs/03 §3.9.4). */
                double tol = 8.0, hx, hy;
                int cx = lx >= il + iw * 0.5 ? 1 : 0;
                int cy = ly >= it + ih * 0.5 ? 1 : 0;
                shell->image_selected = 1;
                shell->image_sel_start = is;
                shell->image_sel_end = ie;
                hx = cx ? il + iw : il;
                hy = cy ? it + ih : it;
                if (fabs(lx - hx) <= tol && fabs(ly - hy) <= tol) {
                    shell->image_resize_active = 1;
                    shell->image_resize_corner = (cy ? 2 : 0) | cx;
                    shell->image_resize_start = is;
                    shell->image_resize_end = ie;
                    shell->image_resize_x0 = lx;
                    shell->image_resize_y0 = ly;
                    shell->image_resize_w0 = iw;
                    shell->image_resize_h0 = ih;
                }
                gesture_frame = 1;
            } else {
                int bi = -1, col = -1;
                double tw = 0.0, bx = 0.0;
                shell->image_selected = 0;
                if (yamd_doc_view_table_boundary(&shell->view, lx, doc_y, 5.0, &bi, &col, &tw,
                                                 &bx)) {
                    size_t bs = 0, be = 0;
                    if (yamd_doc_view_block_range(&shell->view, bi, &bs, &be) == 0) {
                        shell->table_resize_active = 1;
                        shell->table_resize_start = bs;
                        shell->table_resize_col = col;
                        shell->table_resize_x0 = lx;
                        shell->table_resize_x = lx;
                        shell->table_resize_width = tw;
                        gesture_frame = 1;
                    }
                } else if (shell->table_hover_valid) {
                    cui_vec2 mp = cui_mouse_pos(ctx);
                    double relx = (double)mp.x - shell->table_hover_x;
                    double rely = (double)mp.y - shell->table_hover_y;
                    int kind = 0;
                    if (shell->table_hover_row >= 1 && relx >= 0.0 && relx <= 10.0) kind = 1;
                    else if (shell->table_hover_row == 0 && rely >= 0.0 && rely <= 6.0) kind = 2;
                    if (kind) {
                        shell->table_drag_armed = kind;
                        shell->table_drag_active = 0;
                        shell->table_drag_block = shell->table_hover_block;
                        shell->table_drag_from_row = shell->table_hover_row;
                        shell->table_drag_target_row = shell->table_hover_row;
                        shell->table_drag_from_col = shell->table_hover_col;
                        shell->table_drag_target_col = shell->table_hover_col;
                        shell->table_drag_start = shell->table_hover_start;
                        shell->table_drag_x0 = (double)mp.x;
                        shell->table_drag_y0 = (double)mp.y;
                        gesture_frame = 1;
                    }
                }
            }
        }
        if (gesture_frame) {
            shell->click_pending = 0;
            cui_request_component_focus(ctx, (cui_id)canvas_id);
        }
        /* A click in the document places the caret, in whichever view is
         * running. The canvas reports it with the position it was pressed at,
         * so nothing here guesses where the pointer is; the rectangle is last
         * frame's, which is the one the click hit.
         *
         * Three gestures, one hit test. CUI reports `pressed` while the button
         * is held and `clicked` on the release, so: the press puts both ends of
         * the selection on the byte; holding the button and moving the pointer
         * moves the caret only (the anchor stays where the press put it); and a
         * click that did not drag, landing on the same spot within half a
         * second of the last, selects the word under it. A drag never counts as
         * half of a double click. */
        if (!gesture_frame &&
            !shell_slash_popup_contains(shell, shell->canvas_x + canvas.mouse.x,
                                        shell->canvas_y + canvas.mouse.y) &&
            (canvas.clicked || canvas.pressed || shell->press_active) && shell->canvas_w > 0.0f &&
            shell->canvas_h > 0.0f) {
        size_t offset = 0;
        int hit;
        int checkbox_hit = 0;
        int link_hit = 0;
        /* Canvas-local already: CUI measures the pointer from the rectangle it
         * hit-tested, which is the one this frame's paint will draw over. */
        double x = (double)canvas.mouse.x;
        double y = (double)canvas.mouse.y;
        if (shell->render && canvas.clicked && (cui_key_mods(ctx) & CUI_MOD_CTRL)) {
            char url[2048];
            if (yamd_doc_view_link_at(&shell->view, x,
                                      y + yamd_doc_view_scroll_y(&shell->view), url,
                                      sizeof url)) {
                /* Ctrl+Click opens the link instead of placing the caret. The
                 * app decides whether it is an external address (confirm), an
                 * anchor, an existing file, or a file to create. */
                link_hit = 1;
                snprintf(shell->link_click_target, sizeof shell->link_click_target, "%s", url);
                shell->link_click_pending = 1;
                shell->press_active = 0;
                shell->press_moved = 0;
                shell->have_click = 0;
                shell->image_selected = 0;
            }
        }
        if (!link_hit && shell->render && (canvas.clicked || canvas.pressed)) {
            size_t marker = 0;
            if (yamd_doc_view_checkbox_at(&shell->view, x,
                                          y + yamd_doc_view_scroll_y(&shell->view), &marker)) {
                checkbox_hit = 1;
                if (canvas.clicked && !(shell->press_active && shell->press_moved)) {
                    shell->task_toggle_at = marker;
                    shell->task_toggle_pending = 1;
                } else if (!canvas.clicked) {
                    shell->press_active = 0;
                    shell->press_moved = 0;
                }
            }
        }
        if (link_hit || checkbox_hit) {
            shell->have_click = 0;
            hit = -1;
            offset = 0;
        } else if (shell->render) {
            hit = yamd_doc_view_hit(&shell->view, x, y + yamd_doc_view_scroll_y(&shell->view),
                                    &offset);
        } else {
            hit = yamd_editor_hit(&shell->editor, ctx, frame->doc, (float)x, (float)y, &offset);
        }
        if (!link_hit && !checkbox_hit && hit == 0 && canvas.clicked) {
            /* A completed click arrives on the release. CUI may report the press
             * in the same frame (down and up between frames) or a frame earlier;
             * `press_active` says which, and a click whose press was seen has
             * already placed the caret. A release after a drag is not a click for
             * our purposes: it must not collapse the selection the drag made. */
            int dragged = shell->press_active && shell->press_moved;
            int was_held = shell->press_active;
            shell->press_active = 0;
            if (dragged) {
                shell->have_click = 0;
            } else {
                double now = cui_time(ctx);
                int dbl;
                if (!was_held) {
                    shell->click_anchor = offset;
                    shell->click_offset = offset;
                    shell->click_pending = 1;
                    shell->click_set_anchor = 1;
                }
                dbl = shell->have_click && now - shell->last_click_time <= 0.5 &&
                      fabs(x - (double)shell->last_click_x) <= 4.0 &&
                      fabs(y - (double)shell->last_click_y) <= 4.0;
                if (dbl) {
                    size_t ws = offset, we = offset;
                    (void)yamd_doc_word_at(frame->doc, offset, &ws, &we);
                    shell->click_anchor = ws;
                    shell->click_offset = we;
                    shell->click_pending = 1;
                    shell->click_set_anchor = 1;
                }
                shell->have_click = !dbl;
                shell->last_click_time = now;
                shell->last_click_x = (float)x;
                shell->last_click_y = (float)y;
            }
        } else if (!link_hit && !checkbox_hit && hit == 0 && canvas.pressed) {
            if (!shell->press_active) {
                shell->click_anchor = offset;
                shell->click_offset = offset;
                shell->click_pending = 1;
                shell->click_set_anchor = 1;
                shell->press_offset = offset;
                shell->press_moved = 0;
                shell->press_active = 1;
            } else if (offset != shell->press_offset) {
                shell->press_moved = 1;
            }
            if (shell->press_moved) {
                shell->click_offset = offset;
                shell->click_pending = 1;
                shell->click_set_anchor = 0;
            }
        } else if (!link_hit && !checkbox_hit && shell->press_active) {
            /* Released where no offset could be taken (outside the canvas). */
            shell->press_active = 0;
        }
        /* Clicking the document is also asking to type in it. */
        cui_request_component_focus(ctx, (cui_id)canvas_id);
    }
    }

    /* The pickers are submitted every frame like the close dialog: CUI needs
     * the closed frame to reset the dialog state and return focus, otherwise a
     * second open starts from stale modal state (Esc would not close it). */
    {
        char picked[1024];
        picked[0] = '\0';
        if (cui_file_picker(ctx, "image-cache-picker", &shell->cache_picker_open, picked,
                            sizeof picked, .title = YAMD_T("Choose image cache folder"), .folders = true,
                            .start = shell->cache_picker_start)) {
            snprintf(shell->pending_cache_dir, sizeof shell->pending_cache_dir, "%s", picked);
            shell->cache_dir_pending = 1;
        }
    }
    {
        char picked[1024];
        picked[0] = '\0';
        if (cui_file_picker(ctx, "spell-dictionary-picker", &shell->spell_picker_open, picked,
                            sizeof picked, .title = YAMD_T("Choose spelling dictionary"),
                            .start = shell->spell_picker_start, .filter = "*.dic",
                            .filter_label = YAMD_T("Hunspell dictionary"), .all_files_toggle = true) &&
            picked[0]) {
            snprintf(shell->preferences_spell_dictionary,
                     sizeof shell->preferences_spell_dictionary, "%s", picked);
            shell->preferences_spell_check = true;
        }
    }
    {
        char picked[1024];
        picked[0] = '\0';
        if (cui_file_picker(ctx, "open-file-picker", &shell->open_picker_open, picked,
                            sizeof picked, .title = YAMD_T("Open"),
                            .start = shell->open_picker_start,
                            .filter = "*.md;*.markdown;*.mdown;*.mkd;*.qmd;*.html;*.htm;"
                                      "*.xhtml;*.docx;*.tex;*.latex;*.opml;*.epub;*.rst;"
                                      "*.rest;*.org;*.mediawiki;*.wiki;*.dokuwiki;*.doku;"
                                      "*.textile",
                            .filter_label = YAMD_T("Markdown / Import"), .all_files_toggle = true,
                            .on_confirm = shell->open_confirm,
                            .confirm_user = shell->open_confirm_user) &&
            picked[0] && !shell->open_confirm) {
            snprintf(shell->file_open_path, sizeof shell->file_open_path, "%s", picked);
            shell->file_open_offset = 0;
            shell->file_open_has_offset = 0;
            shell->file_open_pending = 1;
        }
    }
    {
        char picked[1024];
        picked[0] = '\0';
        if (cui_file_picker(ctx, "save-as-picker", &shell->save_as_picker_open, picked,
                            sizeof picked, .title = YAMD_T("Save As"), .save = true,
                            .start = shell->save_as_picker_start,
                            .name = shell->save_as_picker_name,
                            .filter = "*.md;*.markdown;*.mdown;*.mkd;*.qmd",
                            .filter_label = YAMD_T("Markdown"), .confirm_overwrite = true,
                            .on_confirm = shell->save_as_confirm,
                            .confirm_user = shell->save_as_confirm_user) &&
            picked[0] && !shell->save_as_confirm) {
            snprintf(shell->save_as_path, sizeof shell->save_as_path, "%s", picked);
            shell->save_as_pending = 1;
        }
    }
    {
        char picked[1024];
        const char *ptitle = YAMD_T("Export HTML");
        const char *pfilter = "*.html;*.htm";
        const char *plabel = YAMD_T("HTML");
        picked[0] = '\0';
        if (shell->export_external) {
            ptitle = YAMD_T("External Command Output");
            pfilter = "*.*";
            plabel = YAMD_T("All files");
        } else if (shell->export_work.format == YAMD_EXPORT_PDF) {
            ptitle = YAMD_T("Export PDF");
            pfilter = "*.pdf";
            plabel = "PDF";
        } else if (shell->export_work.format == YAMD_EXPORT_IMAGE) {
            if (shell->export_work.image_format == YAMD_IMAGE_FORMAT_JPEG) {
                ptitle = YAMD_T("Export JPEG");
                pfilter = "*.jpg;*.jpeg";
                plabel = "JPEG";
            } else {
                ptitle = YAMD_T("Export Image");
                pfilter = "*.png";
                plabel = "PNG";
            }
        } else if (shell->export_work.format == YAMD_EXPORT_LATEX) {
            ptitle = YAMD_T("Export LaTeX");
            pfilter = "*.tex";
            plabel = "LaTeX";
        } else if (shell->export_work.format == YAMD_EXPORT_RTF) {
            ptitle = YAMD_T("Export RTF");
            pfilter = "*.rtf";
            plabel = "RTF";
        } else if (shell->export_work.format == YAMD_EXPORT_MEDIAWIKI) {
            ptitle = YAMD_T("Export MediaWiki");
            pfilter = "*.mediawiki";
            plabel = "MediaWiki";
        } else if (shell->export_work.format == YAMD_EXPORT_DOCX) {
            ptitle = YAMD_T("Export DOCX");
            pfilter = "*.docx";
            plabel = "DOCX";
        } else if (shell->export_work.format == YAMD_EXPORT_ODT) {
            ptitle = YAMD_T("Export ODT");
            pfilter = "*.odt";
            plabel = "ODT";
        } else if (shell->export_work.format == YAMD_EXPORT_EPUB) {
            ptitle = YAMD_T("Export ePub");
            pfilter = "*.epub";
            plabel = "ePub";
        }
        if (cui_file_picker(ctx, "export-picker", &shell->export_picker_open, picked,
                            sizeof picked, .title = ptitle, .save = true,
                            .start = shell->export_picker_start,
                            .name = shell->export_picker_name,
                            .filter = pfilter, .filter_label = plabel,
                            .confirm_overwrite = true) &&
            picked[0]) {
            snprintf(shell->export_path, sizeof shell->export_path, "%s", picked);
            shell->export_pending = 1;
        }
    }
    {
        char picked[1024];
        picked[0] = '\0';
        if (cui_file_picker(ctx, "image-picker", &shell->image_picker_open, picked,
                            sizeof picked, .title = YAMD_T("Insert Image"),
                            .start = shell->image_picker_start,
                            .filter = "*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.webp;*.avif;*.svg;*.tga",
                            .filter_label = YAMD_T("Images")) &&
            picked[0]) {
            snprintf(shell->image_insert_path, sizeof shell->image_insert_path, "%s", picked);
            shell->image_insert_pending = 1;
        }
    }
    {
        char picked[1024];
        picked[0] = '\0';
        if (cui_file_picker(ctx, "image-ops-folder-picker", &shell->image_ops_folder_picker_open,
                            picked, sizeof picked, .title = YAMD_T("Choose image folder"),
                            .folders = true, .start = shell->image_ops_folder_start) &&
            picked[0]) {
            snprintf(shell->image_ops_folder, sizeof shell->image_ops_folder, "%s", picked);
        }
    }
    if (shell->conflict_open) build_conflict_dialog(shell, ui);
    else {
        build_close_dialog(shell, ui);
        build_quick_open(shell, ui, frame);
        {
            yamd_shell_command pal_cmd = build_command_palette(shell, ui, frame->doc);
            if (pal_cmd != YAMD_CMD_NONE && chosen == YAMD_CMD_NONE) chosen = pal_cmd;
        }
        build_fs_prompt(shell, ui);
        build_table_dialog(shell, ui);
        build_table_count_dialog(shell, ui);
        build_upload_confirm_dialog(shell, ui);
        build_external_confirm_dialog(shell, ui);
        build_link_confirm_dialog(shell, ui);
        build_image_ops_dialog(shell, ui, frame->doc);
        build_upload_settings_dialog(shell, ui);
        build_preferences_dialog(shell, ui, frame->doc);
        build_upload_result_dialog(shell, ui);
        build_about_dialog(shell, ui);
        build_update_dialog(shell, ui);
        build_export_dialog(shell, ui);
    }
    if (shell->diagram_board_open) build_diagram_board_dialog(shell, ui);
    shell->enlarge_ui_ptr = ui;
    if (shell->enlarge_open) {
        build_enlarge_dialog(shell, ui, frame);
    } else {
        if (shell->enlarge_hook_installed) {
            yamd_ui_set_modal_key_hook(ui, NULL, NULL);
            shell->enlarge_hook_installed = false;
        }
        if (shell->enlarge_os_fs_owned || shell->enlarge_present) shell_enlarge_restore_fs(shell);
        if (shell->enlarge_tex != YAMD_UI_IMAGE_NONE) shell_enlarge_free_texture(shell);
        yamd_ui_set_ime_enabled(ui, 1);
    }
    {
        char picked[1024];
        cui_file_picker_opts fpo;
        picked[0] = '\0';
        memset(&fpo, 0, sizeof fpo);
        fpo.title = YAMD_T("Export annotated PNG");
        fpo.save = true;
        fpo.start = shell->enlarge_png_dir[0] ? shell->enlarge_png_dir : NULL;
        fpo.name = shell->enlarge_png_name[0] ? shell->enlarge_png_name : "annotated.png";
        fpo.filter = "*.png";
        fpo.filter_label = "PNG";
        fpo.confirm_overwrite = true;
        if (cui_file_picker_ex(ctx, "enlarge-png-picker", &shell->enlarge_png_picker_open, picked,
                               sizeof picked, &fpo) &&
            picked[0]) {
            snprintf(shell->enlarge_export_path, sizeof shell->enlarge_export_path, "%s", picked);
            shell->enlarge_export_pending = 1;
        }
    }
    if (shell->enlarge_export_pending) {
        char ebuf[256];
        const char *epath;
        const char *base;
        ebuf[0] = '\0';
        shell->enlarge_export_pending = 0;
        epath = shell->enlarge_export_path;
        if (yamd_shell_enlarge_export_png(shell, epath, ebuf, sizeof ebuf)) {
            base = strrchr(epath, '/');
            {
                const char *bs = strrchr(epath, '\\');
                if (bs && (!base || bs > base)) base = bs;
            }
            base = base ? base + 1 : epath;
            snprintf(shell->enlarge_export_msg, sizeof shell->enlarge_export_msg, "%s %.200s",
                     YAMD_T("Saved:"), base);
        } else {
            snprintf(shell->enlarge_export_msg, sizeof shell->enlarge_export_msg, "%s: %s",
                     YAMD_T("Export failed"), ebuf[0] ? ebuf : "");
        }
        shell->enlarge_export_msg_frames = 360;
    }
    shell->status_bar_built = 0;
    if (shell->show_status_bar) {
        build_status_bar(shell, ui, frame);
        shell->status_bar_built = 1;
    }
    if (shell->emoji_open && shell->emoji_count > 0) build_emoji_popup(shell, ui);
    if (shell->wiki_open && !shell_table_modal(shell) && !shell->emoji_open)
        build_wiki_picker(shell, ui);
    if (!shell->slash_open) shell->slash_visible_count = 0;
    if (shell->slash_open && !shell_table_modal(shell) && !shell->wiki_open)
        build_slash_popup(shell, ui);
    build_selection_toolbar(shell, ui, frame->doc);
    if (shell->preferences_refocus && !shell_table_modal(shell)) {
        shell->preferences_refocus = 0;
        if (shell->canvas_id) cui_request_component_focus(ctx, (cui_id)shell->canvas_id);
    }
    /* The document keeps the keyboard unless a text field asks for it. A press
     * on a plain control - a menu item, a toolbar or status bar button, a tab,
     * a sidebar row - moves CUI's focus off the canvas (menu items even clear
     * it), and the canvas would then drop every key until it is clicked again.
     * A press that did not focus a text field is a request to keep typing in
     * the document, so hand component input back to the canvas once nothing
     * else holds the keyboard (a text field still being edited on this frame
     * keeps it; the pending request waits for it to let go). */
    if (shell->canvas_id && !shell_table_modal(shell) && !shell_picker_open(shell) &&
        (cui_mouse_clicked(ctx, CUI_MOUSE_LEFT) || cui_mouse_clicked(ctx, CUI_MOUSE_RIGHT)) &&
        cui_focused_id(ctx) != (cui_id)shell->canvas_id)
        shell->canvas_focus_pending = 1;
    if (shell->canvas_focus_pending && !shell_table_modal(shell) && !shell_picker_open(shell) &&
        !shell->find_open && !cui_wants_keyboard(ctx)) {
        shell->canvas_focus_pending = 0;
        if (shell->canvas_id) cui_request_component_focus(ctx, (cui_id)shell->canvas_id);
    }
    if (shell->cache_dir_pending) {
        shell->cache_dir_pending = 0;
        chosen = YAMD_CMD_SET_CACHE_DIR;
    } else if (chosen == YAMD_CMD_NONE && !shell->conflict_open &&
               !shell->close_prompt_open && !shell->quick_open_open && !shell->palette_open &&
               !shell->fs_prompt_open && !shell->table_dialog_open &&
               !shell->table_count_dialog_open && !shell->upload_confirm_open &&
               !shell->external_confirm_open && !shell->link_confirm_open &&
               !shell->image_ops_open &&
               !shell->upload_settings_open && !shell->upload_result_open &&
               !shell->about_open && !shell->update_open &&
               !shell->preferences_open && !shell->export_dialog_open &&
               !shell->diagram_board_open && !shell->enlarge_open &&
               !shell->export_picker_open && !shell_picker_open(shell)) {
        chosen = take_shortcut(ui, shell);
    }
    return chosen;
}

int yamd_shell_command_enabled(const yamd_shell *shell, const yamd_ui *ui,
                               const yamd_doc *doc, yamd_command cmd) {
    const yamd_cmd_entry *entry = yamd_cmd_find(cmd);
    if (!entry || !doc) return 0;
    return !cmd_disabled(shell, ui, doc, entry);
}

int yamd_shell_palette_entry_enabled(const yamd_shell *shell, const yamd_ui *ui,
                                     const yamd_doc *doc, const yamd_cmd_entry *entry) {
    if (!entry || !doc) return 0;
    return !cmd_disabled_palette(shell, ui, doc, entry);
}

int yamd_shell_palette_command_enabled(const yamd_shell *shell, const yamd_ui *ui,
                                       const yamd_doc *doc, yamd_command cmd) {
    const yamd_cmd_entry *entry = yamd_cmd_find(cmd);
    if (!entry || !doc) return 0;
    return !cmd_disabled_palette(shell, ui, doc, entry);
}

int yamd_shell_palette_shortcut_text(const yamd_shell *shell, yamd_command cmd,
                                     char *out, size_t cap) {
    const yamd_cmd_entry *entry;
    yamd_hotkey hk;
    if (!shell || !out || cap == 0) return 0;
    out[0] = '\0';
    entry = yamd_cmd_find(cmd);
    if (!entry) return 0;
    if (!yamd_keymap_is_known(&shell->keymap, cmd)) {
        if (!entry->shortcut || !entry->shortcut[0]) return 0;
        snprintf(out, cap, "%s", entry->shortcut);
        return 1;
    }
    hk = yamd_keymap_binding(&shell->keymap, cmd);
    if (hk.key == YAMD_HOTKEY_KEY_NONE) return 0;
    if (!yamd_keymap_format_combo(hk, out, cap)) {
        out[0] = '\0';
        return 0;
    }
    return out[0] != '\0';
}
