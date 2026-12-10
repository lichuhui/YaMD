#include "shell/shell.h"
#include "core/text_util.h"

#include <cui/cui.h>

#include <stdio.h>
#include <string.h>

void yamd_shell_init(yamd_shell *shell) {
    memset(shell, 0, sizeof *shell);
    yamd_editor_init(&shell->editor);
    shell->dark = 0;
}

/* The menu bar from docs/03 §3.7: the M0 slice is File, Edit, View and Help.
 * The full command table arrives in M10 (docs/06 §6.5.11), which builds these
 * same menus from it. */
static yamd_shell_command build_menu_bar(yamd_shell *shell, yamd_ui *ui, const yamd_doc *doc) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command chosen = YAMD_CMD_NONE;

    cui_menu_bar(ctx, "menubar") {
        cui_menu_bar_menu(ctx, "File") {
            if (cui_menu_item(ctx, "New")) chosen = YAMD_CMD_NEW;
            if (cui_menu_item(ctx, "Open...")) chosen = YAMD_CMD_OPEN;
            if (cui_menu_item(ctx, "Save", .shortcut = "Ctrl+S", .disabled = doc->path == NULL))
                chosen = YAMD_CMD_SAVE;
            if (cui_menu_item(ctx, "Save As...", .shortcut = "Ctrl+Shift+S")) chosen = YAMD_CMD_SAVE_AS;
            cui_menu_separator(ctx);
            if (cui_menu_item(ctx, "Exit")) chosen = YAMD_CMD_EXIT;
        }
        cui_menu_bar_menu(ctx, "Edit") {
            if (cui_menu_item(ctx, "Undo", .shortcut = "Ctrl+Z", .disabled = true)) chosen = YAMD_CMD_UNDO;
            if (cui_menu_item(ctx, "Redo", .shortcut = "Ctrl+Y", .disabled = true)) chosen = YAMD_CMD_REDO;
            cui_menu_separator(ctx);
            if (cui_menu_item(ctx, "Cut", .shortcut = "Ctrl+X", .disabled = true)) chosen = YAMD_CMD_CUT;
            if (cui_menu_item(ctx, "Copy", .shortcut = "Ctrl+C", .disabled = true)) chosen = YAMD_CMD_COPY;
            if (cui_menu_item(ctx, "Paste", .shortcut = "Ctrl+V")) chosen = YAMD_CMD_PASTE;
            cui_menu_separator(ctx);
            if (cui_menu_item(ctx, "Find...", .shortcut = "Ctrl+F")) chosen = YAMD_CMD_FIND;
        }
        cui_menu_bar_menu(ctx, "View") {
            if (cui_menu_item(ctx, "Source mode", .shortcut = "Ctrl+/")) chosen = YAMD_CMD_SOURCE_MODE;
            if (cui_menu_item(ctx, "Dark mode", .checked = shell->dark != 0)) chosen = YAMD_CMD_TOGGLE_DARK;
        }
        cui_menu_bar_menu(ctx, "Help") {
            if (cui_menu_item(ctx, "About YaMD")) chosen = YAMD_CMD_ABOUT;
        }
    }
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
    yamd_text_line_col(doc->buf ? doc->buf : "", doc->len, doc->caret, &line, &col);
    snprintf(left, sizeof left, "Ln %d, Col %d", line, col);

    cui_status_bar(ctx, "status") {
        cui_status_bar_text(ctx, left);
        cui_status_bar_spacer(ctx);
        cui_status_bar_text(ctx, "UTF-8");
        cui_status_bar_text(ctx, doc->eol == YAMD_EOL_CRLF ? "CRLF" : doc->eol == YAMD_EOL_CR ? "CR" : "LF");
        cui_status_bar_text(ctx, doc->modified ? "Unsaved" : "Saved");
    }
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
    (void)ctx;
    ui = yamd_ui_from_ctx(ctx);
    if (!ui) return;
    p->shell->canvas_x = rect.x;
    p->shell->canvas_y = rect.y;
    p->shell->canvas_w = rect.w;
    p->shell->canvas_h = rect.h;
    yamd_editor_paint(&p->shell->editor, ui, p->doc, rect.w, rect.h);
}

yamd_shell_command yamd_shell_build(yamd_shell *shell, yamd_ui *ui, const yamd_shell_frame *frame) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command chosen;
    yamd_canvas_paint_user paint_user;
    cui_canvas_opts canvas_opts;

    shell->frames_built++;
    chosen = build_menu_bar(shell, ui, frame->doc);
    build_tabs(ui, frame);

    paint_user.shell = shell;
    paint_user.doc = frame->doc;
    /* Focusable with component input: the editor routes its own keys, as
     * docs/03 §3.3 says the editing canvas is built. */
    canvas_opts.focusable = true;
    canvas_opts.component_input = true;
    (void)cui_canvas_ex(ctx, "editor", CUI_FILL, CUI_FILL, paint_document, &paint_user,
                        sizeof paint_user, &canvas_opts);

    build_status_bar(ui, frame->doc);
    return chosen;
}
