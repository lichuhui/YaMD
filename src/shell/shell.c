#include "shell/shell.h"
#include "service/image.h"
#include "core/text_util.h"

#include <cui/cui.h>

#include <math.h>
#include <stdio.h>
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

/* The caret, drawn into the pixels the blocks were painted into. Two points
 * wide at the run's height, in the text colour: a shape the theme decides the
 * colour of, not a literal.
 *
 * A block that carries no box (it is outside the index's kept range) draws no
 * caret: the block is a number at that moment, and painting a caret at a
 * guessed position is worse than painting none - the next frame, after the
 * follow, has the real one. */
static void paint_caret(void *user, yamd_canvas *canvas, double scale, double origin_y) {
    yamd_shell *shell = (yamd_shell *)user;
    double x = 0.0, y = 0.0, h = 0.0;
    yamd_rgba ink;

    if (!shell || !canvas) return;
    if (yamd_doc_view_caret(&shell->view, shell->view.caret, &x, &y, &h) != 0) return;
    /* Off screen above: not drawn. The canvas would clip the bar to the sliver
     * that reaches past the edge - the same dot the source view's caret became
     * when the wheel had scrolled its line away. */
    if (y < origin_y || y >= origin_y + shell->view.height) return;
    ink = yamd_theme_color(&shell->view.theme, YAMD_THEME_TEXT);
    yamd_canvas_fill(canvas, x * scale, (y - origin_y) * scale, 2.0 * scale, h * scale, ink);
}

void yamd_shell_init(yamd_shell *shell) {
    memset(shell, 0, sizeof *shell);
    yamd_editor_init(&shell->editor);
    yamd_doc_view_init(&shell->view);
    /* The rendered view is what the window opens on: a document, not its
     * source (docs/03 §3.1). Source mode is one command away. */
    shell->render = 1;
    shell->dark = 0;
    shell->view.overlay = paint_caret;
    shell->view.overlay_user = shell;
}

void yamd_shell_free(yamd_shell *shell) {
    if (!shell) return;
    /* The view holds a picture in the context it last painted into, so it has
     * to go before the window's context does. */
    yamd_doc_view_free(&shell->view);
}

void yamd_shell_set_fonts(yamd_shell *shell, const struct yamd_font_chain *fonts) {
    if (!shell) return;
    yamd_doc_view_set_fonts(&shell->view, fonts);
}

/* The window's accelerators, keyed by the key the window system named and the
 * modifiers that make it. CUI's `.shortcut` on a menu item is a *label* -
 * nothing reads it for a binding - so a window that wants Ctrl+S to save has to
 * look for the key itself, and this table is that look-up. The menu prints the
 * same label beside the same command, which is as much as one table can keep in
 * step without generating the other.
 *
 * Only commands that exist are listed: a shortcut for a greyed-out item would
 * either do nothing (a lie) or report "arrives in a later milestone" (worse).
 * The modifier is always the primary one (Ctrl here, Command on the Mac), which
 * is why there is no field for it - a table that spelled it on every row would
 * have three chances to disagree with itself. */
static const struct {
    int mods;
    cui_key key;
    yamd_shell_command command;
} k_shortcuts[] = {
    { CUI_MOD_PRIMARY, CUI_KEY_S, YAMD_CMD_SAVE },
    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_S, YAMD_CMD_SAVE_AS },
    { CUI_MOD_PRIMARY, CUI_KEY_SLASH, YAMD_CMD_SOURCE_MODE },
    { CUI_MOD_PRIMARY, CUI_KEY_C, YAMD_CMD_COPY },
    { CUI_MOD_PRIMARY, CUI_KEY_X, YAMD_CMD_CUT },
    { CUI_MOD_PRIMARY, CUI_KEY_V, YAMD_CMD_PASTE },
    { CUI_MOD_PRIMARY, CUI_KEY_B, YAMD_CMD_BOLD },
    { CUI_MOD_PRIMARY, CUI_KEY_I, YAMD_CMD_ITALIC },
    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_GRAVE, YAMD_CMD_CODE },
    { CUI_MOD_PRIMARY, CUI_KEY_K, YAMD_CMD_LINK },
#if defined(__APPLE__)
    { CUI_MOD_CTRL | CUI_MOD_SHIFT, CUI_KEY_GRAVE, YAMD_CMD_STRIKE },
#else
    { CUI_MOD_ALT | CUI_MOD_SHIFT, CUI_KEY_5, YAMD_CMD_STRIKE },
#endif
    { CUI_MOD_PRIMARY, CUI_KEY_0, YAMD_CMD_PARAGRAPH },
    { CUI_MOD_PRIMARY, CUI_KEY_1, YAMD_CMD_HEADING_1 },
    { CUI_MOD_PRIMARY, CUI_KEY_2, YAMD_CMD_HEADING_2 },
    { CUI_MOD_PRIMARY, CUI_KEY_3, YAMD_CMD_HEADING_3 },
    { CUI_MOD_PRIMARY, CUI_KEY_4, YAMD_CMD_HEADING_4 },
    { CUI_MOD_PRIMARY, CUI_KEY_5, YAMD_CMD_HEADING_5 },
    { CUI_MOD_PRIMARY, CUI_KEY_6, YAMD_CMD_HEADING_6 }
};

/* Is this key an accelerator? Asked by the capture before it takes a key: an
 * accelerator left to CUI is one `cui_key_pressed` reports, which is the only
 * way the frame below can see it. */
static int shell_wants_key(void *user, const yamd_ui_event *ev) {
    size_t i;
    int mods;
    (void)user;
    if (!ev || ev->kind != YAMD_UI_EVENT_KEY) return 1;
    mods = (ev->ctrl ? CUI_MOD_CTRL : 0) | (ev->shift ? CUI_MOD_SHIFT : 0) |
           (ev->alt ? CUI_MOD_ALT : 0) | (ev->super ? CUI_MOD_SUPER : 0);
    for (i = 0; i < sizeof k_shortcuts / sizeof k_shortcuts[0]; i++) {
        if (k_shortcuts[i].key == (cui_key)ev->raw && k_shortcuts[i].mods == mods) return 0;
    }
    return 1;
}

/* The accelerator this frame, if any. The key is read from CUI's own state (the
 * capture left it there), so this is the same `cui_shortcut` a popup uses. */
static yamd_shell_command take_shortcut(yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    size_t i;
    for (i = 0; i < sizeof k_shortcuts / sizeof k_shortcuts[0]; i++) {
        if (cui_shortcut(ctx, k_shortcuts[i].mods, k_shortcuts[i].key))
            return k_shortcuts[i].command;
    }
    return YAMD_CMD_NONE;
}

/* The menu bar from docs/03 §3.7: the M0 slice is File, Edit, View and Help.
 * The full command table arrives in M10 (docs/06 §6.5.11), which builds these
 * same menus from it. */
/* Paste is greyed when there is nothing to paste: asking the clipboard is a
 * platform call, cheap on the window's cache and free on a headless adapter. */
static int has_clipboard(const yamd_ui *ui) {
    const char *text = yamd_ui_clipboard(ui);
    return text && text[0] != '\0';
}

static yamd_shell_command build_menu_bar(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command chosen = YAMD_CMD_NONE;

    cui_menu_bar_begin(ctx, "menubar", NULL);
    if (cui_menu_bar_menu_begin(ctx, "File", NULL)) {
        if (cui_menu_item_ex(ctx, "New", NULL)) chosen = YAMD_CMD_NEW;
        if (cui_menu_item_ex(ctx, "Open...", NULL)) chosen = YAMD_CMD_OPEN;
        if (cui_menu_item(ctx, "Save", .shortcut = "Ctrl+S", .disabled = doc->path == NULL))
            chosen = YAMD_CMD_SAVE;
        if (cui_menu_item(ctx, "Save As...", .shortcut = "Ctrl+Shift+S")) chosen = YAMD_CMD_SAVE_AS;
        cui_menu_separator(ctx);
        if (cui_menu_item_ex(ctx, "Exit", NULL)) chosen = YAMD_CMD_EXIT;
        cui_menu_bar_menu_end(ctx);
    }
    if (cui_menu_bar_menu_begin(ctx, "Edit", NULL)) {
        if (cui_menu_item(ctx, "Undo", .shortcut = "Ctrl+Z", .disabled = true)) chosen = YAMD_CMD_UNDO;
        if (cui_menu_item(ctx, "Redo", .shortcut = "Ctrl+Y", .disabled = true)) chosen = YAMD_CMD_REDO;
        cui_menu_separator(ctx);
        if (cui_menu_item(ctx, "Cut", .shortcut = "Ctrl+X",
                          .disabled = !yamd_doc_has_selection(doc)))
            chosen = YAMD_CMD_CUT;
        if (cui_menu_item(ctx, "Copy", .shortcut = "Ctrl+C",
                          .disabled = !yamd_doc_has_selection(doc)))
            chosen = YAMD_CMD_COPY;
        if (cui_menu_item(ctx, "Paste", .shortcut = "Ctrl+V", .disabled = !has_clipboard(ui)))
            chosen = YAMD_CMD_PASTE;
        cui_menu_separator(ctx);
        if (cui_menu_item(ctx, "Find...", .shortcut = "Ctrl+F")) chosen = YAMD_CMD_FIND;
        cui_menu_bar_menu_end(ctx);
    }
    if (cui_menu_bar_menu_begin(ctx, "View", NULL)) {
        if (cui_menu_item(ctx, "Source mode", .shortcut = "Ctrl+/", .checked = shell->render == 0))
            chosen = YAMD_CMD_SOURCE_MODE;
        if (cui_menu_item(ctx, "Dark mode", .checked = shell->dark != 0)) chosen = YAMD_CMD_TOGGLE_DARK;
        cui_menu_separator(ctx);
        if (cui_menu_item(ctx, "Remote images",
                          .checked = yamd_image_cache_remote_allowed(
                              yamd_doc_view_image_cache(&shell->view))))
            chosen = YAMD_CMD_TOGGLE_REMOTE_IMAGES;
        if (cui_menu_item_ex(ctx, "Image cache folder...", NULL)) {
            shell->cache_picker_open = 1;
            if (!yamd_image_cache_effective_dir(yamd_doc_view_image_cache(&shell->view),
                                                shell->cache_picker_start,
                                                sizeof shell->cache_picker_start))
                shell->cache_picker_start[0] = '\0';
        }
        cui_menu_bar_menu_end(ctx);
    }
    if (cui_menu_bar_menu_begin(ctx, "Format", NULL)) {
        if (cui_menu_item(ctx, "Bold", .shortcut = "Ctrl+B")) chosen = YAMD_CMD_BOLD;
        if (cui_menu_item(ctx, "Italic", .shortcut = "Ctrl+I")) chosen = YAMD_CMD_ITALIC;
        if (cui_menu_item(ctx, "Inline Code", .shortcut = "Ctrl+Shift+`")) chosen = YAMD_CMD_CODE;
#if defined(__APPLE__)
        if (cui_menu_item(ctx, "Strikethrough", .shortcut = "Ctrl+Shift+`"))
            chosen = YAMD_CMD_STRIKE;
#else
        if (cui_menu_item(ctx, "Strikethrough", .shortcut = "Alt+Shift+5"))
            chosen = YAMD_CMD_STRIKE;
#endif
        cui_menu_separator(ctx);
        if (cui_menu_item(ctx, "Link", .shortcut = "Ctrl+K")) chosen = YAMD_CMD_LINK;
        cui_menu_separator(ctx);
        if (cui_menu_item(ctx, "Heading 1", .shortcut = "Ctrl+1")) chosen = YAMD_CMD_HEADING_1;
        if (cui_menu_item(ctx, "Heading 2", .shortcut = "Ctrl+2")) chosen = YAMD_CMD_HEADING_2;
        if (cui_menu_item(ctx, "Heading 3", .shortcut = "Ctrl+3")) chosen = YAMD_CMD_HEADING_3;
        if (cui_menu_item(ctx, "Heading 4", .shortcut = "Ctrl+4")) chosen = YAMD_CMD_HEADING_4;
        if (cui_menu_item(ctx, "Heading 5", .shortcut = "Ctrl+5")) chosen = YAMD_CMD_HEADING_5;
        if (cui_menu_item(ctx, "Heading 6", .shortcut = "Ctrl+6")) chosen = YAMD_CMD_HEADING_6;
        cui_menu_separator(ctx);
        if (cui_menu_item(ctx, "Paragraph", .shortcut = "Ctrl+0")) chosen = YAMD_CMD_PARAGRAPH;
        cui_menu_bar_menu_end(ctx);
    }
    if (cui_menu_bar_menu_begin(ctx, "Help", NULL)) {
        if (cui_menu_item_ex(ctx, "About YaMD", NULL)) chosen = YAMD_CMD_ABOUT;
        cui_menu_bar_menu_end(ctx);
    }
    cui_menu_bar_end(ctx);
    return chosen;
}

/* One tab, for the document that is open. Several documents and their closing
 * rules are M5's work (docs/06 §6.5.6); M0 has exactly one. */
static void build_tabs(yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_doc_tab tabs[1];
    int active = 0;
    tabs[0].title = frame->title ? frame->title : "Untitled";
    tabs[0].icon = NULL;
    tabs[0].tooltip = NULL;
    tabs[0].dirty = frame->doc->modified != 0;
    (void)cui_doc_tabs(ctx, "tabs", tabs, 1, &active, .no_close = true);
}

static void build_status_bar(yamd_ui *ui, const yamd_doc *doc) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    char left[128];
    int line = 1, col = 1;
    /* The document's line index, not a scan from the start of the buffer: the
     * scan is O(caret), which is the whole file when the caret sits at the end
     * - 33 ms per frame on the 10 MB document, in the status bar alone
     * (TC-LAY-013). */
    yamd_doc_line_col(doc, doc->caret, &line, &col);
    snprintf(left, sizeof left, "Ln %d, Col %d", line, col);

    cui_status_bar_begin(ctx, "status", NULL);
    cui_status_bar_text_ex(ctx, left, NULL);
    cui_status_bar_spacer(ctx);
    cui_status_bar_text_ex(ctx, "UTF-8", NULL);
    cui_status_bar_text_ex(ctx, doc->eol == YAMD_EOL_CRLF ? "CRLF" : doc->eol == YAMD_EOL_CR ? "CR" : "LF", NULL);
    cui_status_bar_text_ex(ctx, doc->modified ? "Unsaved" : "Saved", NULL);
    cui_status_bar_end(ctx);
}

/* The paint callback runs after layout, with this frame's final rectangle, so
 * the canvas is what records where the document was drawn. */
typedef struct yamd_canvas_paint_user {
    yamd_shell *shell;
    const yamd_doc *doc;
} yamd_canvas_paint_user;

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
    if (p->shell->render) {
        /* The rendered view paints its own pixels and hands them over as one
         * picture; the source view draws text runs through the widget layer. */
        (void)yamd_doc_view_paint(&p->shell->view, ui, rect.x, rect.y, rect.w, rect.h);
        return;
    }
    yamd_editor_paint(&p->shell->editor, ui, p->doc, rect.x, rect.y, rect.w, rect.h);
}

yamd_shell_command yamd_shell_build(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command chosen;
    yamd_canvas_paint_user paint_user;
    cui_canvas_opts canvas_opts;
    cui_canvas_result canvas;
    uint32_t canvas_id;

    shell->frames_built++;
    /* The wheel goes into the queue before the canvas is built, so the route
     * sees the notch in the frame it landed in (TC-SHELL-010). */
    yamd_ui_take_wheel(ui);
    chosen = build_menu_bar(shell, ui, frame->doc);
    build_tabs(ui, frame);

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
        shell->view.follow = 1;
    }

    paint_user.shell = shell;
    paint_user.doc = frame->doc;
    /* Focusable with component input: the editor routes its own keys, as
     * docs/03 §3.3 says the editing canvas is built. */
    canvas_opts.focusable = true;
    canvas_opts.component_input = true;
    canvas = cui_canvas_ex(ctx, "editor", CUI_FILL, CUI_FILL, paint_document, &paint_user,
                           sizeof paint_user, &canvas_opts);
    /* The canvas takes the window's keys from here on: one queued event per
     * press, and the route decides whether it was the canvas's business
     * (docs/04 §4.3, TC-SHELL-009). */
    canvas_id = (uint32_t)cui_last_id(ctx);
    /* The accelerators have to reach CUI's key state, so the capture is told
     * which keys are not the canvas's before it takes any. */
    yamd_ui_set_key_filter(ui, shell_wants_key, shell);
    yamd_ui_capture_keys(ui, canvas_id);
    /* On the first frame the canvas gets the keyboard without a click: a
     * document that is open should be typable, not "click here first". A later
     * frame leaves focus alone, so a click elsewhere is not undone. */
    if (shell->frames_built == 1) cui_request_component_focus(ctx, (cui_id)canvas_id);

    /* A click in the document places the caret, in whichever view is running.
     * The canvas reports it with the position it was pressed at, so nothing here
     * guesses where the pointer is; the rectangle is last frame's, which is the
     * one the click hit.
     *
     * Three gestures, one hit test. CUI reports `pressed` while the button is
     * held and `clicked` on the release, so: the press puts both ends of the
     * selection on the byte; holding the button and moving the pointer moves the
     * caret only (the anchor stays where the press put it); and a click that
     * did not drag, landing on the same spot within half a second of the last,
     * selects the word under it. A drag never counts as half of a double
     * click. */
    if ((canvas.clicked || canvas.pressed || shell->press_active) && shell->canvas_w > 0.0f &&
        shell->canvas_h > 0.0f) {
        size_t offset = 0;
        int hit;
        int checkbox_hit = 0;
        /* Canvas-local already: CUI measures the pointer from the rectangle it
         * hit-tested, which is the one this frame's paint will draw over. */
        double x = (double)canvas.mouse.x;
        double y = (double)canvas.mouse.y;
        if (shell->render && (canvas.clicked || canvas.pressed)) {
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
        if (checkbox_hit) {
            shell->have_click = 0;
            hit = -1;
            offset = 0;
        } else if (shell->render) {
            hit = yamd_doc_view_hit(&shell->view, x, y + yamd_doc_view_scroll_y(&shell->view),
                                    &offset);
        } else {
            hit = yamd_editor_hit(&shell->editor, ctx, frame->doc, (float)x, (float)y, &offset);
        }
        if (!checkbox_hit && hit == 0 && canvas.clicked) {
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
        } else if (!checkbox_hit && hit == 0 && canvas.pressed) {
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
        } else if (!checkbox_hit && shell->press_active) {
            /* Released where no offset could be taken (outside the canvas). */
            shell->press_active = 0;
        }
        /* Clicking the document is also asking to type in it. */
        cui_request_component_focus(ctx, (cui_id)canvas_id);
    }

    if (shell->cache_picker_open) {
        char picked[1024];
        picked[0] = '\0';
        if (cui_file_picker(ctx, "image-cache-picker", &shell->cache_picker_open, picked,
                            sizeof picked, .title = "Choose image cache folder", .folders = true,
                            .start = shell->cache_picker_start)) {
            snprintf(shell->pending_cache_dir, sizeof shell->pending_cache_dir, "%s", picked);
            shell->cache_dir_pending = 1;
        }
    }
    build_status_bar(ui, frame->doc);
    if (shell->cache_dir_pending) {
        shell->cache_dir_pending = 0;
        chosen = YAMD_CMD_SET_CACHE_DIR;
    } else if (chosen == YAMD_CMD_NONE) {
        chosen = take_shortcut(ui);
    }
    return chosen;
}
