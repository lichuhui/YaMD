#include "shell/shell.h"
#include "core/text_util.h"

#include <cui/cui.h>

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

/* The menu bar from docs/03 §3.7: the M0 slice is File, Edit, View and Help.
 * The full command table arrives in M10 (docs/06 §6.5.11), which builds these
 * same menus from it. */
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
        if (cui_menu_item(ctx, "Cut", .shortcut = "Ctrl+X", .disabled = true)) chosen = YAMD_CMD_CUT;
        if (cui_menu_item(ctx, "Copy", .shortcut = "Ctrl+C", .disabled = true)) chosen = YAMD_CMD_COPY;
        if (cui_menu_item(ctx, "Paste", .shortcut = "Ctrl+V")) chosen = YAMD_CMD_PASTE;
        cui_menu_separator(ctx);
        if (cui_menu_item(ctx, "Find...", .shortcut = "Ctrl+F")) chosen = YAMD_CMD_FIND;
        cui_menu_bar_menu_end(ctx);
    }
    if (cui_menu_bar_menu_begin(ctx, "View", NULL)) {
        if (cui_menu_item(ctx, "Source mode", .shortcut = "Ctrl+/", .checked = shell->render == 0))
            chosen = YAMD_CMD_SOURCE_MODE;
        if (cui_menu_item(ctx, "Dark mode", .checked = shell->dark != 0)) chosen = YAMD_CMD_TOGGLE_DARK;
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
    yamd_editor_paint(&p->shell->editor, ui, p->doc, rect.w, rect.h);
}

yamd_shell_command yamd_shell_build(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command chosen;
    yamd_canvas_paint_user paint_user;
    cui_canvas_opts canvas_opts;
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
        shell->view.follow = 1;
    }

    paint_user.shell = shell;
    paint_user.doc = frame->doc;
    /* Focusable with component input: the editor routes its own keys, as
     * docs/03 §3.3 says the editing canvas is built. */
    canvas_opts.focusable = true;
    canvas_opts.component_input = true;
    (void)cui_canvas_ex(ctx, "editor", CUI_FILL, CUI_FILL, paint_document, &paint_user,
                        sizeof paint_user, &canvas_opts);
    /* The canvas takes the window's keys from here on: one queued event per
     * press, and the route decides whether it was the canvas's business
     * (docs/04 §4.3, TC-SHELL-009). */
    canvas_id = (uint32_t)cui_last_id(ctx);
    yamd_ui_capture_keys(ui, canvas_id);
    /* On the first frame the canvas gets the keyboard without a click: a
     * document that is open should be typable, not "click here first". A later
     * frame leaves focus alone, so a click elsewhere is not undone. */
    if (shell->frames_built == 1) cui_request_component_focus(ctx, (cui_id)canvas_id);

    build_status_bar(ui, frame->doc);
    return chosen;
}
