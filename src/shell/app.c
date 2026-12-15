#include "shell/app.h"
#include "service/file.h"
#include "support/log.h"

#include <stdio.h>
#include <string.h>

void yamd_app_init(yamd_app *app) {
    memset(app, 0, sizeof *app);
    yamd_doc_init(&app->doc);
    yamd_shell_init(&app->shell);
}

void yamd_app_free(yamd_app *app) {
    if (!app) return;
    /* The shell's view holds a picture in the window's context: free it while
     * the context is still alive. */
    yamd_shell_free(&app->shell);
    yamd_font_chain_free(app->view_fonts);
    yamd_face_free(app->view_face);
    app->view_fonts = NULL;
    app->view_face = NULL;
    yamd_doc_free(&app->doc);
}

/* A plain TTF, not a collection: the sfnt reader parses single faces, so
 * `.ttc` (msyh, PingFang, Noto CJK) would load as "this font failed", which is
 * the truth but a useless one. SimHei covers Chinese and Latin and ships with
 * Windows; the others are the same idea on the other platforms. */
static const char *const k_view_font_candidates[] = {
#if defined(_WIN32)
    "C:////Windows////Fonts////simhei.ttf",
    "C:////Windows////Fonts////simkai.ttf",
    "C:////Windows////Fonts////arial.ttf",
#elif defined(__APPLE__)
    "/System/Library/Fonts/Supplemental/Arial.ttf",
    "/Library/Fonts/Arial.ttf",
#else
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
#endif
    NULL
};

const char *yamd_app_load_fonts(yamd_app *app) {
    int i;
    if (!app) return NULL;
    if (app->view_fonts) return "loaded";
    for (i = 0; k_view_font_candidates[i]; i++) {
        yamd_face_status status = YAMD_FACE_OK;
        yamd_face *face = NULL;
        if (yamd_face_load_file(k_view_font_candidates[i], &face, &status) != 0 || !face)
            continue;
        app->view_fonts = yamd_font_chain_new();
        if (!app->view_fonts || yamd_font_chain_add(app->view_fonts, face) != 0) {
            yamd_font_chain_free(app->view_fonts);
            app->view_fonts = NULL;
            yamd_face_free(face);
            continue;
        }
        app->view_face = face;
        yamd_shell_set_fonts(&app->shell, app->view_fonts);
        return k_view_font_candidates[i];
    }
    return NULL;
}

int yamd_app_start(yamd_app *app, const char *path) {
    char err[256];
    (void)yamd_app_load_fonts(app);
    if (!path) {
        yamd_app_title(app);
        return 1;
    }
    if (!yamd_file_open(&app->doc, path, err, sizeof err)) {
        /* A path that does not exist starts a new document there: docs/06
         * TC-FILE-015. The path is kept so that Save writes it. */
        if (yamd_doc_set_path(&app->doc, path)) {
            snprintf(app->message, sizeof app->message, "%s", err);
            yamd_log_write(YAMD_LOG_WARN, "%s", err);
            yamd_app_title(app);
            return 1;
        }
        snprintf(app->message, sizeof app->message, "%s", err);
        return 0;
    }
    yamd_app_title(app);
    return 1;
}

const char *yamd_app_title(yamd_app *app) {
    const char *base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled";
    snprintf(app->title, sizeof app->title, "%s%s - YaMD", base, app->doc.modified ? " *" : "");
    return app->title;
}

/* A new empty row for the table block [start, end): as many cells as its first
 * line has, each two spaces wide, appended after the last row. The caret goes
 * into the first cell of the new row. Returns 1 when the row went in. */
static int append_table_row(yamd_app *app, size_t start, size_t end) {
    const char *text = yamd_doc_text(&app->doc);
    char row[1024];
    size_t n = 0, i, line_end = start, pipes = 0, nl = 0;
    int cols, lead, trail;

    while (line_end < end && line_end < app->doc.len && text[line_end] != '\n' &&
           text[line_end] != '\r')
        line_end++;
    for (i = start; i < line_end; i++)
        if (text[i] == '|') pipes++;
    if (pipes == 0) return 0;
    lead = text[start] == '|';
    trail = line_end > start && text[line_end - 1] == '|';
    cols = (int)pipes + (lead && trail ? -1 : 1);
    if (cols < 1 || cols > 64) return 0;
    if (end > start && text[end - 1] != '\n') {
        row[n++] = '\n';
        nl = 1;
    }
    row[n++] = '|';
    for (i = 0; i < (size_t)cols; i++) {
        row[n++] = ' ';
        row[n++] = ' ';
        row[n++] = '|';
    }
    row[n++] = '\n';
    if (!yamd_doc_replace(&app->doc, end, end, row, n)) return 0;
    app->doc.caret = app->doc.anchor = end + nl + 2; /* after "| " */
    return 1;
}

/* The editor's route: every event the canvas can use is handled here, and
 * anything it declines falls through to CUI so menus and fields keep working
 * (docs/04 §4.3 step 2). */
static int route_input(void *user, const yamd_ui_event *ev) {
    yamd_app *app = (yamd_app *)user;
    switch (ev->kind) {
    case YAMD_UI_EVENT_KEY: {
        /* Shift turns every movement into an extension of the selection: the
         * caret moves, the anchor stays. The movement functions below move the
         * caret (and by default drop the selection), so the anchor is saved
         * here and put back when the key was a shifted one. */
        int extend = ev->shift != 0;
        size_t anchor = app->doc.anchor;
        int handled = 1, is_move = 1;

        /* Ctrl+A: the whole document is the selection, both views. */
        if (ev->ctrl && !ev->alt && ev->key == YAMD_UI_KEY_A) {
            yamd_doc_select_all(&app->doc);
            return 1;
        }
        /* Up and down move by what the reader sees. In the rendered view that is
         * a line of the layout - a wrapped paragraph's second line is one step,
         * and a heading is one step - so the view does the arithmetic; in the
         * source view it is a line of the file. Either way the column the reader
         * was in is kept, which is why the movement lives with the view each
         * time rather than in the document. */
        if (ev->key == YAMD_UI_KEY_UP || ev->key == YAMD_UI_KEY_DOWN) {
            int dir = ev->key == YAMD_UI_KEY_UP ? -1 : 1;
            if (app->shell.render) {
                size_t at = app->doc.caret;
                if (yamd_doc_view_move_line(&app->shell.view, app->doc.caret, dir, &at) == 0)
                    app->doc.caret = at;
                else
                    yamd_doc_view_reveal(&app->shell.view);
            } else if (!yamd_editor_move_line(&app->shell.editor, &app->doc, dir)) {
                /* The first line has no line above it, but the key still means
                 * "show me the caret": the wheel may have taken the view away,
                 * and leaving the caret off screen - or sliced to a sliver at
                 * the edge - is not an answer to a key press. */
                yamd_editor_reveal(&app->shell.editor);
            }
        } else if (ev->key == YAMD_UI_KEY_HOME || ev->key == YAMD_UI_KEY_END) {
            /* HOME and END mean "this line's ends" in both views, and the line
             * is the view's to name: in the source it is the file's line, in the
             * rendered view the line box the caret sits in. Ctrl turns them into
             * the document's ends, which are the same in either view. */
            int to_end = ev->key == YAMD_UI_KEY_END;
            if (ev->ctrl) {
                size_t want = to_end ? app->doc.len : 0;
                if (app->doc.caret != want) app->doc.caret = want;
                else if (app->shell.render) yamd_doc_view_reveal(&app->shell.view);
                else yamd_editor_reveal(&app->shell.editor);
            } else if (app->shell.render) {
                size_t at = app->doc.caret;
                if (yamd_doc_view_move_to(&app->shell.view, app->doc.caret, to_end, &at) == 0)
                    app->doc.caret = at;
                else
                    yamd_doc_view_reveal(&app->shell.view);
            } else if (!yamd_editor_move_to(&app->shell.editor, &app->doc, to_end)) {
                yamd_editor_reveal(&app->shell.editor);
            }
        } else if (ev->key == YAMD_UI_KEY_PAGE_UP || ev->key == YAMD_UI_KEY_PAGE_DOWN) {
            /* A page is a screenful of what the view shows: the source counts
             * its lines, the rendered view its line boxes. */
            int dir = ev->key == YAMD_UI_KEY_PAGE_UP ? -1 : 1;
            if (app->shell.render) {
                size_t at = app->doc.caret;
                if (yamd_doc_view_page(&app->shell.view, app->doc.caret, dir, &at) == 0)
                    app->doc.caret = at;
                else
                    yamd_doc_view_reveal(&app->shell.view);
            } else if (!yamd_editor_page(&app->shell.editor, &app->doc, dir)) {
                yamd_editor_reveal(&app->shell.editor);
            }
        } else if (ev->key == YAMD_UI_KEY_TAB) {
            /* Tab walks the cells of a table (Shift+Tab back); from the last
             * cell it adds a row, which is what a reader typing a table wants
             * and what a Tab that falls through to CUI (focus moves to the next
             * widget) never gives them. Outside a table it does nothing in the
             * rendered view - there is nothing to indent - and inserts a tab in
             * the source, which is a plain text editor's answer. */
            if (app->shell.render) {
                size_t at = app->doc.caret;
                int rc = yamd_doc_view_table_next_cell(&app->shell.view, &app->doc,
                                                       app->doc.caret, ev->shift ? -1 : 1, &at);
                if (rc == 0) {
                    app->doc.caret = at;
                } else if (rc == 2 && !ev->shift) {
                    int bi = yamd_doc_view_block_at(&app->shell.view, app->doc.caret);
                    size_t bs = 0, be = 0;
                    if (bi >= 0 && yamd_doc_view_block_range(&app->shell.view, bi, &bs, &be) == 0 &&
                        append_table_row(app, bs, be))
                        yamd_app_title(app);
                }
            } else if (yamd_doc_insert(&app->doc, "\t", 1)) {
                yamd_app_title(app);
            }
        } else if (app->shell.render &&
                   (ev->key == YAMD_UI_KEY_LEFT || ev->key == YAMD_UI_KEY_RIGHT)) {
            /* Left and right in the rendered view move between the places a
             * caret can be *seen*: one character inside a run, and the next
             * run's edge across the bytes the rendered state hides (a bold
             * word's stars, a heading's hashes, a table's pipes). */
            size_t at = app->doc.caret;
            if (yamd_doc_view_step(&app->shell.view, app->doc.caret,
                                   ev->key == YAMD_UI_KEY_RIGHT ? 1 : -1, &at) == 0)
                app->doc.caret = at;
            else
                yamd_doc_view_reveal(&app->shell.view);
        } else if (extend && (ev->key == YAMD_UI_KEY_LEFT || ev->key == YAMD_UI_KEY_RIGHT)) {
            /* Source view with Shift: the plain left/right would collapse the
             * selection to its edge before moving; an extension keeps it. */
            yamd_doc_extend(&app->doc, ev->key == YAMD_UI_KEY_RIGHT ? 1 : -1);
        } else {
            /* Anything else is the editor's (typing, Delete, Backspace,
             * Enter): those collapse the selection, they are not movements. */
            is_move = 0;
            if (yamd_editor_key(&app->doc, (yamd_ui_key)ev->key, ev->ctrl, ev->shift, ev->alt))
                yamd_app_title(app);
            else if (ev->key != YAMD_UI_KEY_LEFT && ev->key != YAMD_UI_KEY_RIGHT)
                handled = 0;
        }
        if (handled && is_move) {
            if (extend) app->doc.anchor = anchor;
            else app->doc.anchor = app->doc.caret;
        }
        return handled;
    }
    case YAMD_UI_EVENT_TEXT:
        if (yamd_editor_text(&app->doc, ev->text, ev->text_len)) {
            yamd_app_title(app);
            return 1;
        }
        return 0;
    case YAMD_UI_EVENT_SCROLL: {
        /* One notch is three lines of body text, whichever view is running, and
         * the offset is the canvas's in both (docs/03 §3.2).
         *
         * The sign is the platform's, and `dy` is the raw wheel delta: positive
         * when the wheel turns away from the reader (WM_MOUSEWHEEL's positive
         * zDelta, X11's Button4), and that is "towards the top" everywhere -
         * CUI's own editor writes `sy -= dy * line`, and the X11 backend sends
         * +1 for the wheel-up button. Both offsets here count forward with a
         * larger number (the viewport's top in points), so a positive delta
         * *subtracts*. A headless case that drives its own sign will happily
         * agree with either reading; only a real wheel says which is right. */
        const double line = app->shell.render
                                ? (double)app->shell.view.layout.font_size *
                                      (double)app->shell.view.layout.line_height
                                : (double)app->shell.editor.font_size *
                                      (double)app->shell.editor.line_height;
        const double delta = -(double)ev->dy * 3.0 * line;
        if (app->shell.render) {
            /* The rendered view keeps its own clamped offset and answers -1
             * only when there is no view at all. */
            return yamd_doc_view_scroll_by(&app->shell.view, delta) == 0;
        }
        return yamd_editor_scroll_by(&app->shell.editor, delta);
    }
    default:
        return 0;
    }
}

yamd_shell_command yamd_app_frame(yamd_app *app, yamd_ui *ui) {
    yamd_shell_frame frame;
    yamd_shell_command cmd;
    frame.doc = &app->doc;
    frame.title = yamd_app_title(app);
    cmd = yamd_shell_build(&app->shell, ui, &frame);
    /* A click in the document: the shell says which byte, the document moves the
     * caret there. The caret belongs to the text, so it is the app that applies
     * it - `frame.doc` is const so that a view cannot move the caret behind the
     * app's back, and moving a caret is not an edit, so nothing is marked
     * modified. */
    if (app->shell.click_pending) {
        app->shell.click_pending = 0;
        app->doc.caret = app->shell.click_offset;
        if (app->shell.click_set_anchor) app->doc.anchor = app->shell.click_anchor;
    }
    yamd_ui_dispatch(ui, route_input, app);
    return cmd;
}

int yamd_app_command(yamd_app *app, yamd_shell_command cmd) {
    char err[256];
    app->message[0] = '\0';
    switch (cmd) {
    case YAMD_CMD_NONE:
        return 1;
    case YAMD_CMD_SAVE:
        if (!app->doc.path) {
            snprintf(app->message, sizeof app->message, "the document has no path yet");
            return 0;
        }
        if (!yamd_file_save(&app->doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, "%s", err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return 0;
        }
        yamd_app_title(app);
        return 1;
    case YAMD_CMD_TOGGLE_DARK:
        app->shell.dark = !app->shell.dark;
        return 1;
    case YAMD_CMD_SOURCE_MODE:
        /* The same canvas, two ways of drawing it: the Markdown source as
         * plain text, or the document laid out and painted. */
        app->shell.render = !app->shell.render;
        return 1;
    case YAMD_CMD_EXIT:
        app->quit = 1;
        return 1;
    default:
        /* Commands whose behaviour belongs to a later milestone report it
         * instead of pretending to work. */
        snprintf(app->message, sizeof app->message, "this command arrives in a later milestone");
        return 0;
    }
}
