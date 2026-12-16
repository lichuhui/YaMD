#include "shell/app.h"
#include "core/edit_rules.h"
#include "core/format.h"
#include "core/grapheme.h"
#include "core/utf8.h"
#include "core/version.h"
#include "service/file.h"
#include "service/image.h"
#include "support/clock.h"
#include "support/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void yamd_app_init(yamd_app *app) {
    memset(app, 0, sizeof *app);
    yamd_doc_init(&app->doc);
    yamd_shell_init(&app->shell);
    yamd_settings_defaults(&app->settings);
    (void)yamd_settings_default_path(app->settings_path, sizeof app->settings_path);
    (void)yamd_recovery_dir_from_config(app->settings_path, app->recovery_dir,
                                        sizeof app->recovery_dir);
    /* Defaults until yamd_app_start loads config.jsonc (see there). */
    yamd_doc_view_set_remote_images(&app->shell.view, app->settings.remote_images);
}

void yamd_app_free(yamd_app *app) {
    if (!app) return;
    /* A clean document needs no recovery snapshot; an unsaved one keeps it so
     * the next start can offer the draft back. */
    if (app->snapshot_active && !app->doc.modified && app->recovery_dir[0])
        (void)yamd_recovery_remove(app->recovery_dir, app->recovery_key);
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

static void app_apply_image_settings(yamd_app *app) {
    yamd_doc_view_set_remote_images(&app->shell.view, app->settings.remote_images);
    yamd_doc_view_set_image_cache_dir(&app->shell.view,
                                      app->settings.cache_dir[0] ? app->settings.cache_dir : NULL);
}

/* Drops the active recovery snapshot (after a successful save, reload or New)
 * and forgets the schedule for the current dirty episode. */
static void app_recovery_clear(yamd_app *app, int remove_file) {
    if (remove_file && app->snapshot_active && app->recovery_dir[0])
        (void)yamd_recovery_remove(app->recovery_dir, app->recovery_key);
    app->snapshot_active = 0;
    app->snapshot_armed = 0;
}

/* Restores a snapshot found in the recovery directory. The document opens
 * with the original path (or untitled), modified and marked as recovered so
 * the title says so and the user decides whether to save. */
static int app_try_recover(yamd_app *app, const char *path) {
    yamd_recovery_snapshot snap;
    const char *use_path;
    const char *base;

    if (!app->recovery_dir[0]) return 0;
    if (!yamd_recovery_find(app->recovery_dir, path, &snap)) return 0;
    if (!yamd_doc_set_text(&app->doc, snap.text, snap.text_len)) {
        yamd_recovery_snapshot_free(&snap);
        return 0;
    }
    use_path = snap.path && snap.path[0] ? snap.path : NULL;
    if (!yamd_doc_set_path(&app->doc, use_path)) {
        yamd_recovery_snapshot_free(&snap);
        return 0;
    }
    app->doc.encoding = snap.encoding;
    app->doc.bom = snap.bom;
    app->doc.eol = snap.eol;
    {
        size_t len = app->doc.len;
        const char *text = yamd_doc_text(&app->doc);
        size_t caret = snap.caret > len ? len : snap.caret;
        size_t anchor = snap.anchor > len ? len : snap.anchor;
        while (caret > 0 && !yamd_grapheme_is_boundary(text, len, caret)) caret--;
        while (anchor > 0 && !yamd_grapheme_is_boundary(text, len, anchor)) anchor--;
        app->doc.caret = caret;
        app->doc.anchor = anchor;
    }
    app->doc.modified = 1;
    app->recovered = 1;
    app->snapshot_active = 1;
    app->snapshot_armed = 1;
    app->snapshot_next_at = yamd_clock_now() + 10.0;
    app->autosave_armed = 0;
    snprintf(app->recovery_key, sizeof app->recovery_key, "%s", snap.path ? snap.path : "");
    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled";
    snprintf(app->message, sizeof app->message, "Recovered unsaved changes for %.200s", base);
    yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
    yamd_recovery_snapshot_free(&snap);
    yamd_app_title(app);
    return 1;
}

int yamd_app_start(yamd_app *app, const char *path) {
    char err[256];
    (void)yamd_app_load_fonts(app);
    if (app->settings_path[0]) (void)yamd_settings_load(&app->settings, app->settings_path);
    app_apply_image_settings(app);
    app->recovery_dir[0] = '\0';
    if (app->settings_path[0])
        (void)yamd_recovery_dir_from_config(app->settings_path, app->recovery_dir,
                                            sizeof app->recovery_dir);
    if (app_try_recover(app, path)) return 1;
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
    snprintf(app->title, sizeof app->title, "%s%s%s - YaMD", base,
             app->recovered ? " (Recovered)" : "", app->doc.modified ? " *" : "");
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

/* The selected bytes, copied into a fresh NUL-terminated buffer: what Cut and
 * Copy put on the clipboard. Returns NULL when there is no selection or no
 * memory for the copy. */
static char *selected_bytes(const yamd_doc *doc, size_t *len) {
    size_t a = 0, b = 0;
    char *buf;
    if (!yamd_doc_selection(doc, &a, &b)) return NULL;
    buf = (char *)malloc(b - a + 1);
    if (!buf) return NULL;
    memcpy(buf, yamd_doc_text(doc) + a, b - a);
    buf[b - a] = '\0';
    *len = b - a;
    return buf;
}

/* The clipboard's text with its line breaks in the document's style: CRLF and
 * a lone CR both count as one break, and the break written is the document's
 * own EOL. Pasting from another app must not leave mixed endings behind. */
static char *paste_newlines(const char *text, size_t len, yamd_eol eol, size_t *out_len) {
    const char *brk = eol == YAMD_EOL_CRLF ? "\r\n" : eol == YAMD_EOL_CR ? "\r" : "\n";
    size_t bl = eol == YAMD_EOL_CRLF ? 2 : 1;
    size_t i, n = 0;
    char *out = (char *)malloc(len * bl + 1);
    if (!out) return NULL;
    for (i = 0; i < len; i++) {
        if (text[i] == '\r') {
            if (i + 1 < len && text[i + 1] == '\n') i++;
            memcpy(out + n, brk, bl);
            n += bl;
        } else if (text[i] == '\n') {
            memcpy(out + n, brk, bl);
            n += bl;
        } else {
            out[n++] = text[i];
        }
    }
    out[n] = '\0';
    *out_len = n;
    return out;
}

/* Copy or Cut: the selection goes to the clipboard, and Cut then removes it. */
static int clipboard_take(yamd_app *app, int cut) {
    size_t len = 0;
    char *buf = selected_bytes(&app->doc, &len);
    if (!buf) return 1; /* nothing selected: nothing to do */
    if (!app->ui) {
        free(buf);
        snprintf(app->message, sizeof app->message, "no window to reach the clipboard through");
        return 0;
    }
    yamd_ui_clipboard_set(app->ui, buf);
    free(buf);
    if (cut) {
        if (!yamd_doc_backspace(&app->doc)) return 0;
        yamd_app_title(app);
    }
    return 1;
}

/* Paste: the clipboard replaces the selection, or goes in at the caret. */
static int clipboard_paste(yamd_app *app) {
    const char *clip;
    size_t len = 0, n = 0;
    char *buf;

    if (!app->ui) {
        snprintf(app->message, sizeof app->message, "no window to reach the clipboard through");
        return 0;
    }
    clip = yamd_ui_clipboard(app->ui);
    len = clip ? strlen(clip) : 0;
    if (len == 0) return 1; /* an empty clipboard pastes nothing */
    if (!yamd_utf8_valid(clip, len)) {
        snprintf(app->message, sizeof app->message, "the clipboard is not valid UTF-8");
        return 0;
    }
    buf = paste_newlines(clip, len, app->doc.eol, &n);
    if (!buf) {
        snprintf(app->message, sizeof app->message, "out of memory");
        return 0;
    }
    if (!yamd_doc_insert(&app->doc, buf, n)) {
        free(buf);
        snprintf(app->message, sizeof app->message, "the paste could not be applied");
        return 0;
    }
    free(buf);
    yamd_app_title(app);
    return 1;
}

/* The rendered view's parse, but only when it describes the document as it is
 * right now. Several events can arrive in one frame; the first edit makes the
 * tree the frame started with stale, and a rule run on a stale tree would read
 * wrong block ranges. A NULL answer asks the rule to parse for itself. */
static struct yamd_md_document *rendered_md(yamd_app *app) {
    const yamd_doc_view *view = &app->shell.view;
    if (!app->shell.render || !view->md || !view->have_revision ||
        view->source_revision != app->doc.revision)
        return NULL;
    return view->md;
}

/* The editor's route: every event the canvas can use is handled here, and
 * anything it declines falls through to CUI so menus and fields keep working
 * (docs/04 §4.3 step 2). */
static int route_input(void *user, const yamd_ui_event *ev) {
    yamd_app *app = (yamd_app *)user;
    /* Keep the parse current between queued events, not only between frames. */
    if (app->shell.render) (void)yamd_doc_view_sync(&app->shell.view, &app->doc);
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
            /* Tab is never a selection extension: the table/indent rules set
             * the caret (and collapse the anchor) themselves, so the shared
             * Shift handling below must not put the old anchor back. */
            is_move = 0;
            /* Tab walks the cells of a table (Shift+Tab back); from the last
             * cell it adds a row, which is what a reader typing a table wants
             * and what a Tab that falls through to CUI (focus moves to the next
             * widget) never gives them. Outside a table the rendered view
             * applies the block rules of docs/03 §3.6.2 (list indent, paragraph
             * tab, code block indent); a context with no rule (-1) lets CUI
             * move focus. The source view inserts a tab, as a plain text editor
             * does. */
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
                } else if (rc == 1) {
                    int tr = yamd_edit_tab_md(&app->doc, ev->shift, rendered_md(app));
                    if (tr > 0) yamd_app_title(app);
                    else if (tr < 0) handled = 0;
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
        } else if (app->shell.render && !ev->ctrl && !ev->alt &&
                   (ev->key == YAMD_UI_KEY_ENTER || ev->key == YAMD_UI_KEY_BACKSPACE ||
                    ev->key == YAMD_UI_KEY_DELETE)) {
            /* The rendered view applies the block-aware rule tables of
             * docs/03 §3.6.1 and §3.6.3: Enter splits/continues the block the
             * caret is in, Backspace/Delete merge or unwrap it. The source view
             * keeps plain text editing below. All three keys are consumed even
             * when the rule only moves the caret (Enter in a table cell). */
            int changed;
            is_move = 0;
            if (ev->key == YAMD_UI_KEY_ENTER)
                changed = yamd_edit_enter_md(&app->doc, ev->shift, rendered_md(app));
            else if (ev->key == YAMD_UI_KEY_BACKSPACE)
                changed = yamd_edit_backspace_md(&app->doc, rendered_md(app));
            else
                changed = yamd_edit_delete_md(&app->doc, rendered_md(app));
            if (changed) yamd_app_title(app);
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

/* Checks the open file against the identity recorded at open/save. With no
 * unsaved edits an external change reloads immediately and leaves a status
 * notice; with unsaved edits nothing is changed here, because the conflict is
 * resolved in front of the next save (docs/03 §3.9.10). */
static void app_poll_external(yamd_app *app) {
    double now;
    int changed = 0;

    if (!app || !app->doc.path || !app->doc.identity.valid) return;
    now = yamd_clock_now();
    if (!app->external_check_armed) {
        app->external_check_at = now + 2.0;
        app->external_check_armed = 1;
        return;
    }
    if (now < app->external_check_at) return;
    app->external_check_at = now + 2.0;
    if (yamd_file_check_external(&app->doc, &changed) != 0 || !changed) return;
    if (app->doc.modified) return;
    {
        char err[256];
        if (!yamd_file_reload(&app->doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, "cannot reload %.200s: %s",
                     yamd_file_base_name(app->doc.path), err);
            yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
            return;
        }
        app_recovery_clear(app, 1);
        app->recovered = 0;
        snprintf(app->message, sizeof app->message, "File changed on disk; reloaded %.200s",
                 yamd_file_base_name(app->doc.path));
        yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
        yamd_app_title(app);
    }
}

/* One shared timer tick for the two period jobs of docs/03 §3.9.9: recovery
 * snapshots every 10 seconds for any unsaved document (immediately on the first
 * dirty frame, so a kill right after an edit still recovers it), and optional
 * timed autosave at settings.auto_save_interval seconds. Both use the same
 * injectable clock and the same due check. */
static int app_timer_due(int *armed, double *next_at, double now, double delay) {
    if (!*armed) {
        *armed = 1;
        *next_at = now + delay;
        return 0;
    }
    if (now < *next_at) return 0;
    *next_at = now + delay;
    return 1;
}

static void app_file_timers(yamd_app *app) {
    double now = yamd_clock_now();
    char err[256];

    /* Recovery snapshot: always on while the document has unsaved changes. */
    if (app->doc.modified && app->recovery_dir[0]) {
        if (!app->snapshot_armed) {
            app->snapshot_armed = 1;
            app->snapshot_next_at = now;
        }
        if (now >= app->snapshot_next_at) {
            if (yamd_recovery_write(app->recovery_dir, &app->doc, now, err, sizeof err)) {
                app->snapshot_active = 1;
                snprintf(app->recovery_key, sizeof app->recovery_key, "%s",
                         app->doc.path ? app->doc.path : "");
            } else {
                yamd_log_write(YAMD_LOG_WARN, "recovery snapshot: %s", err);
            }
            app->snapshot_next_at = now + 10.0;
        }
    } else {
        app->snapshot_armed = 0;
    }

    /* Timed autosave: optional (interval 0 disables), never while showing a
     * recovered draft the user has not decided to save yet. */
    if (app->settings.auto_save_interval > 0 &&
        app->doc.modified && app->doc.path && !app->recovered) {
        int interval = app->settings.auto_save_interval;
        if (app_timer_due(&app->autosave_armed, &app->autosave_next_at, now, (double)interval)) {
            if (yamd_file_save(&app->doc, err, sizeof err)) {
                app_recovery_clear(app, 1);
                app->recovered = 0;
                snprintf(app->message, sizeof app->message, "Autosaved %.200s",
                         yamd_file_base_name(app->doc.path));
                yamd_log_write(YAMD_LOG_INFO, "%s", app->message);
                yamd_app_title(app);
            } else if (strstr(err, "changed on disk")) {
                snprintf(app->message, sizeof app->message,
                         "Autosave skipped: the file changed on disk");
                yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
            } else {
                snprintf(app->message, sizeof app->message, "Autosave failed: %.200s", err);
                yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
            }
        }
    } else {
        app->autosave_armed = 0;
    }
}

/* Carries out the conflict choice made in the shell dialog. */
static void app_apply_conflict_choice(yamd_app *app, yamd_conflict_choice choice) {
    char err[256];
    switch (choice) {
    case YAMD_CONFLICT_KEEP_MINE:
        if (!yamd_file_save_overwrite(&app->doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, "%s", err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return;
        }
        app_recovery_clear(app, 1);
        app->recovered = 0;
        snprintf(app->message, sizeof app->message, "Saved, overwriting the version on disk");
        yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
        yamd_app_title(app);
        break;
    case YAMD_CONFLICT_RELOAD_DISK:
        if (!yamd_file_reload(&app->doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, "%s", err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return;
        }
        app_recovery_clear(app, 1);
        app->recovered = 0;
        snprintf(app->message, sizeof app->message, "Reloaded the version on disk");
        yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
        yamd_app_title(app);
        break;
    case YAMD_CONFLICT_SAVE_COPY: {
        char copy[1024];
        if (!yamd_file_copy_path(app->doc.path, copy, sizeof copy)) {
            snprintf(app->message, sizeof app->message, "cannot choose a name for the copy");
            return;
        }
        if (!yamd_file_save_copy(&app->doc, copy, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, "%s", err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return;
        }
        snprintf(app->message, sizeof app->message, "Saved a copy to %s",
                 yamd_file_base_name(copy));
        yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
        break;
    }
    case YAMD_CONFLICT_NONE:
    default:
        break;
    }
}

yamd_shell_command yamd_app_frame(yamd_app *app, yamd_ui *ui) {
    yamd_shell_frame frame;
    yamd_shell_command cmd;
    app_poll_external(app);
    app->ui = ui;
    frame.doc = &app->doc;
    frame.title = yamd_app_title(app);
    frame.status = app->message[0] ? app->message : NULL;
    cmd = yamd_shell_build(&app->shell, ui, &frame);
    if (app->shell.conflict_choice != YAMD_CONFLICT_NONE) {
        yamd_conflict_choice choice = app->shell.conflict_choice;
        app->shell.conflict_choice = YAMD_CONFLICT_NONE;
        app_apply_conflict_choice(app, choice);
    }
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
    if (app->shell.task_toggle_pending) {
        app->shell.task_toggle_pending = 0;
        if (yamd_edit_toggle_task(&app->doc, app->shell.task_toggle_at)) yamd_app_title(app);
    }
    yamd_ui_dispatch(ui, route_input, app);
    /* After input: an edit made this frame gets its first recovery snapshot in
     * the same frame, so a kill before the next frame still recovers it. */
    app_file_timers(app);
    return cmd;
}

int yamd_app_command(yamd_app *app, yamd_shell_command cmd) {
    char err[256];
    app->message[0] = '\0';
    switch (cmd) {
    case YAMD_CMD_NONE:
        return 1;
    case YAMD_CMD_NEW:
        /* A fresh untitled document: the old bytes and their undo history go.
         * Asking about unsaved changes belongs to the document-closing flow in
         * M5. */
        if (!yamd_doc_set_text(&app->doc, "", 0)) return 0;
        if (!yamd_doc_set_path(&app->doc, NULL)) return 0;
        app_recovery_clear(app, 1);
        app->recovered = 0;
        app->autosave_armed = 0;
        yamd_app_title(app);
        return 1;
    case YAMD_CMD_UNDO:
        if (yamd_doc_undo(&app->doc)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_REDO:
        if (yamd_doc_redo(&app->doc)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_SAVE: {
        int changed = 0;
        int check;
        if (!app->doc.path) {
            snprintf(app->message, sizeof app->message, "the document has no path yet");
            return 0;
        }
        check = yamd_file_check_external(&app->doc, &changed);
        if (check == 0 && changed) {
            if (!app->doc.modified) {
                /* No edits of ours to risk: reload the external version instead
                 * of writing the stale buffer over it (docs/03 §3.9.10). */
                if (!yamd_file_reload(&app->doc, err, sizeof err)) {
                    snprintf(app->message, sizeof app->message, "%s", err);
                    yamd_log_write(YAMD_LOG_ERROR, "%s", err);
                    return 0;
                }
                app_recovery_clear(app, 1);
                app->recovered = 0;
                snprintf(app->message, sizeof app->message, "File changed on disk; reloaded %s",
                         yamd_file_base_name(app->doc.path));
                yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
                yamd_app_title(app);
                return 1;
            }
            /* Unsaved edits and a changed file: ask before touching the disk. */
            app->shell.conflict_open = true;
            app->shell.conflict_choice = YAMD_CONFLICT_NONE;
            snprintf(app->message, sizeof app->message,
                     "The file changed on disk. Choose how to save your edits.");
            return 0;
        }
        if (!yamd_file_save(&app->doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, "%s", err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return 0;
        }
        app_recovery_clear(app, 1);
        app->recovered = 0;
        app->autosave_armed = 0;
        yamd_app_title(app);
        return 1;
    }
    case YAMD_CMD_COPY:
        return clipboard_take(app, 0);
    case YAMD_CMD_CUT:
        return clipboard_take(app, 1);
    case YAMD_CMD_PASTE:
        return clipboard_paste(app);
    case YAMD_CMD_BOLD:
        if (yamd_format_toggle_inline(&app->doc, YAMD_FORMAT_BOLD)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_ITALIC:
        if (yamd_format_toggle_inline(&app->doc, YAMD_FORMAT_ITALIC)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_STRIKE:
        if (yamd_format_toggle_inline(&app->doc, YAMD_FORMAT_STRIKE)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_CODE:
        if (yamd_format_toggle_inline(&app->doc, YAMD_FORMAT_CODE)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_LINK:
        if (yamd_format_link(&app->doc)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_PARAGRAPH:
    case YAMD_CMD_HEADING_1:
    case YAMD_CMD_HEADING_2:
    case YAMD_CMD_HEADING_3:
    case YAMD_CMD_HEADING_4:
    case YAMD_CMD_HEADING_5:
    case YAMD_CMD_HEADING_6: {
        int level = cmd == YAMD_CMD_PARAGRAPH ? 0 : (int)(cmd - YAMD_CMD_HEADING_1) + 1;
        if (yamd_format_heading(&app->doc, level)) yamd_app_title(app);
        return 1;
    }
    case YAMD_CMD_TOGGLE_DARK:
        app->shell.dark = !app->shell.dark;
        return 1;
    case YAMD_CMD_TOGGLE_REMOTE_IMAGES:
        app->settings.remote_images = !app->settings.remote_images;
        yamd_doc_view_set_remote_images(&app->shell.view, app->settings.remote_images);
        if (!yamd_settings_save(&app->settings, app->settings_path)) {
            snprintf(app->message, sizeof app->message, "cannot write %.230s", app->settings_path);
            return 0;
        }
        return 1;
    case YAMD_CMD_CHOOSE_CACHE_DIR:
        /* The menu item asks for the folder picker; the shell builds the
         * modal and reports the chosen directory as YAMD_CMD_SET_CACHE_DIR. */
        app->shell.cache_picker_open = 1;
        if (!yamd_image_cache_effective_dir(yamd_doc_view_image_cache(&app->shell.view),
                                            app->shell.cache_picker_start,
                                            sizeof app->shell.cache_picker_start))
            app->shell.cache_picker_start[0] = '\0';
        return 1;
    case YAMD_CMD_SET_CACHE_DIR:
        if (!app->shell.pending_cache_dir[0]) return 0;
        snprintf(app->settings.cache_dir, sizeof app->settings.cache_dir, "%s",
                 app->shell.pending_cache_dir);
        yamd_doc_view_set_image_cache_dir(&app->shell.view, app->settings.cache_dir);
        if (!yamd_settings_save(&app->settings, app->settings_path)) {
            snprintf(app->message, sizeof app->message, "cannot write %.230s", app->settings_path);
            return 0;
        }
        return 1;
    case YAMD_CMD_SOURCE_MODE:
        /* The same canvas, two ways of drawing it: the Markdown source as
         * plain text, or the document laid out and painted. */
        app->shell.render = !app->shell.render;
        return 1;
    case YAMD_CMD_ABOUT:
        snprintf(app->message, sizeof app->message, "%s", yamd_version_line());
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
