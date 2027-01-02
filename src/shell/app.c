#include "shell/app.h"
#include "core/edit_rules.h"
#include "core/format.h"
#include "core/grapheme.h"
#include "core/md.h"
#include "core/md_link.h"
#include "core/slash_menu.h"
#include "core/table.h"
#include "core/utf8.h"
#include "core/version.h"
#include "service/export_docx.h"
#include "service/export_epub.h"
#include "service/export_external.h"
#include "service/export_latex.h"
#include "service/export_mediawiki.h"
#include "service/export_odt.h"
#include "service/export_rtf.h"
#include "service/clipboard_html.h"
#include "service/file.h"
#include "service/i18n.h"
#include "service/image.h"
#include "service/image_export.h"
#include "service/image_manage.h"
#include "service/import.h"
#include "service/io.h"
#include "service/version_history.h"
#if defined(_WIN32)
#  include <windows.h>
#  include <shlobj.h>
#endif
#include "service/ipic.h"
#include "service/pdf.h"
#include "service/keymap.h"
#include "service/process.h"
#include "service/search.h"
#include "service/session.h"
#include "service/spell.h"
#include "service/task.h"
#include "service/theme.h"
#include "service/workspace.h"
#include "service/wiki_index.h"
#include "service/backlink_index.h"
#include "support/clock.h"
#include "support/log.h"
#include "support/path.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#endif

typedef struct yamd_ws_job {
    yamd_workspace scanned;
    volatile int cancelled;
} yamd_ws_job;

static void app_workspace_submit_scan(yamd_app *app);
static void app_workspace_poll(yamd_app *app);
static void app_upload_poll(yamd_app *app);
static void app_upload_shutdown(yamd_app *app);
static void app_export_poll(yamd_app *app);
static void app_export_shutdown(yamd_app *app);
static void app_update_poll(yamd_app *app);
static void app_update_shutdown(yamd_app *app);
static void app_update_auto(yamd_app *app);
static int app_open_image_picker(yamd_app *app);
static int app_open_export_picker(yamd_app *app);
static int app_export_start(yamd_app *app, const char *path, const yamd_export_options *o,
                            int remember);
static int app_external_start(yamd_app *app, const char *path);
static void app_external_confirm_finish(yamd_app *app, int accepted);
static void app_export_effective(yamd_app *app, const yamd_export_options *base,
                                 yamd_export_options *out);
static int app_export_default_path(yamd_app *app, const yamd_export_options *o, char *out,
                                   size_t cap);
static const char *app_export_extension(const yamd_export_options *o);
static int app_path_exists(const char *path);
static void app_find_replace_one(yamd_app *app);
static void app_find_replace_all(yamd_app *app);
static bool app_shell_save_as_confirm(void *user, const char *path, char *err, size_t err_cap);
static bool app_shell_open_confirm(void *user, const char *path, char *err, size_t err_cap);
static int app_image_op_apply(yamd_app *app, yamd_image_op op, int rule, const char *root,
                              const char *folder, int upload_preset,
                              const char *upload_command);
static int app_upload_cancel_check(void *user);

/* The recovery directory and session file are both derived from the config
 * path (docs/04 §4.4.8, §4.7.3). A blank settings_path disables both; tests
 * that set it after init call this through yamd_app_start. */
static void app_refresh_dirs(yamd_app *app) {
    app->recovery_dir[0] = '\0';
    app->session_path[0] = '\0';
    app->trash_dir[0] = '\0';
    if (!app->settings_path[0]) return;
    (void)yamd_recovery_dir_from_config(app->settings_path, app->recovery_dir,
                                        sizeof app->recovery_dir);
    (void)yamd_session_path_from_config(app->settings_path, app->session_path,
                                        sizeof app->session_path);
    (void)yamd_fileop_trash_dir_from_config(app->settings_path, app->trash_dir,
                                            sizeof app->trash_dir);
}

/* Removes a snapshot through the background writer when one exists: queued
 * writes finish first so a late write cannot recreate a snapshot that a save
 * just cleared. Falls back to the synchronous removal before any writer. */
static void app_snapshot_remove(yamd_app *app, const char *dir, const char *key) {
    char file[1200], err[256];
    if (!app || !dir || !dir[0]) return;
    if (app->recovery_writer && yamd_recovery_file_path(dir, key, file, sizeof file)) {
        if (!yamd_recovery_writer_remove(app->recovery_writer, file, err, sizeof err))
            yamd_log_write(YAMD_LOG_WARN, "recovery snapshot: %s", err);
        return;
    }
    (void)yamd_recovery_remove(dir, key);
}

/* The document a tab index names: the active one lives in app->doc, the
 * inactive ones in their slot. */
static yamd_doc *app_tab_doc(yamd_app *app, int index) {
    if (!app || index < 0 || index >= app->tab_count) return NULL;
    return index == app->active_tab ? &app->doc : &app->tabs[index].doc;
}

/* Mirrors the active tab's file-state fields into its slot (and captures the
 * current view offsets) so per-tab loops can work on one uniform struct. */
static void app_active_to_slot(yamd_app *app) {
    yamd_app_tab *t;
    if (!app || app->tab_count <= 0 || app->active_tab < 0 ||
        app->active_tab >= app->tab_count)
        return;
    t = &app->tabs[app->active_tab];
    snprintf(t->recovery_key, sizeof t->recovery_key, "%s", app->recovery_key);
    t->snapshot_active = app->snapshot_active;
    t->snapshot_armed = app->snapshot_armed;
    t->snapshot_next_at = app->snapshot_next_at;
    t->autosave_armed = app->autosave_armed;
    t->autosave_next_at = app->autosave_next_at;
    t->external_check_at = app->external_check_at;
    t->external_check_armed = app->external_check_armed;
    t->recovered = app->recovered;
    /* Use the requested offset: after a tab switch it already names the new
     * tab's place while scroll_y still holds the old tab's painted offset. */
    t->view_scroll = app->shell.view.requested_scroll;
    t->editor_scroll = app->shell.editor.scroll_y;
}

static void app_slot_to_active(yamd_app *app) {
    yamd_app_tab *t;
    if (!app || app->tab_count <= 0 || app->active_tab < 0 ||
        app->active_tab >= app->tab_count)
        return;
    t = &app->tabs[app->active_tab];
    snprintf(app->recovery_key, sizeof app->recovery_key, "%s", t->recovery_key);
    app->snapshot_active = t->snapshot_active;
    app->snapshot_armed = t->snapshot_armed;
    app->snapshot_next_at = t->snapshot_next_at;
    app->autosave_armed = t->autosave_armed;
    app->autosave_next_at = t->autosave_next_at;
    app->external_check_at = t->external_check_at;
    app->external_check_armed = t->external_check_armed;
    app->recovered = t->recovered;
}

int yamd_app_remote_images_active(const yamd_app *app) {
    int mode;
    if (!app) return 0;
    mode = app->doc.remote_images_mode;
    return mode >= 0 ? (mode != 0) : (app->settings.remote_images != 0);
}

static void app_record_saved_version(yamd_app *app, const yamd_doc *doc) {
    char store[1024];
    size_t n, i, slash = 0;
    if (!app || !doc || !doc->path || !doc->path[0]) return;
    if (!app->settings_path[0]) return;
    n = strlen(app->settings_path);
    for (i = 0; i < n; i++)
        if (app->settings_path[i] == '/' || app->settings_path[i] == '\x5c') slash = i + 1;
    if (slash == 0 || slash >= sizeof store - 10) return;
    memcpy(store, app->settings_path, slash);
    store[slash] = '\0';
    strncat(store, "versions", sizeof store - strlen(store) - 1);
    (void)yamd_version_history_record(store, doc->path, yamd_doc_text(doc),
                                      doc->len, YAMD_VERSION_HISTORY_DEFAULT_KEEP);
}

void yamd_app_init(yamd_app *app) {
    memset(app, 0, sizeof *app);
    app->shell.wiki_chosen = -1;
    app->shell.slash_commit_index = -1;
    app->slash_session_tab = -1;
    app->dark_synced = -1;
    yamd_doc_init(&app->doc);
    yamd_recent_files_init(&app->recent);
    yamd_shell_init(&app->shell);
    yamd_settings_defaults(&app->settings);
    yamd_recent_files_set_save_history(&app->recent, app->settings.recent_save_history);
    (void)yamd_settings_default_path(app->settings_path, sizeof app->settings_path);
    /* One implicit untitled tab until yamd_app_start opens a path or the
     * session: its active slot's doc is the empty placeholder. */
    app->tab_count = 1;
    app->active_tab = 0;
    app->next_tab_id = 1;
    app->tabs[0].id = 1;
    yamd_doc_init(&app->tabs[0].doc);
    app->close_pending_tab = -1;
    app->close_save_after_index = -1;
    app->shell.save_as_confirm = app_shell_save_as_confirm;
    app->shell.save_as_confirm_user = app;
    app->shell.open_confirm = app_shell_open_confirm;
    app->shell.open_confirm_user = app;
    yamd_workspace_init(&app->workspace);
    app->jump_pending = 0;
    /* Window and sidebar defaults until a session supplies saved state. */
    app->window.valid = 1;
    app->window.x = 0;
    app->window.y = 0;
    app->window.width = 1080;
    app->window.height = 720;
    app->window.maximized = 0;
    app->window.has_position = 0;
    /* The sidebar starts hidden (Typora's default); Ctrl+Shift+L, the View
     * menu or a session that saved it visible shows it. */
    app->sidebar.visible = 0;
    app->sidebar.ratio = 0.25f;
    app->sidebar.panel = YAMD_SIDEBAR_OUTLINE;
    app->sidebar.outline_flat = 0;
    app_refresh_dirs(app);
    /* Defaults until yamd_app_start loads config.jsonc (see there). */
    yamd_doc_view_set_remote_images(&app->shell.view, yamd_app_remote_images_active(app));
    app->backlinks = yamd_backlink_index_create();
    app->spell = yamd_spell_new();
    if (app->spell) yamd_spell_load(app->spell, "", NULL, NULL, 0);
    yamd_doc_view_set_spell_checker(&app->shell.view, app->spell, 0);
}

static void app_unload_view_fonts(yamd_app *app) {
    if (!app) return;
    /* Drop the view's borrow before freeing the chain and faces it reads. */
    yamd_shell_set_fonts(&app->shell, NULL);
    yamd_font_chain_free(app->view_fonts);
    yamd_face_free(app->view_emoji_face);
    yamd_face_free(app->view_korean_face);
    yamd_face_free(app->view_fallback_face);
    yamd_face_free(app->view_face);
    app->view_fonts = NULL;
    app->view_emoji_face = NULL;
    app->view_korean_face = NULL;
    app->view_fallback_face = NULL;
    app->view_face = NULL;
    app->view_font_choice[0] = '\0';
}

void yamd_app_free(yamd_app *app) {
    int i;
    if (!app) return;
    /* Finish a background save first: it may clear the modified flag and the
     * recovery snapshot the cleanup below inspects. */
    (void)yamd_app_flush_save_writes(app);
    /* Let queued snapshots land before the cleanup below inspects them. */
    (void)yamd_app_flush_recovery_writes(app);
    if (app->started && app->session_path[0]) (void)yamd_app_save_session(app);
    if (app->session_writer) {
        yamd_session_writer_free(app->session_writer);
        app->session_writer = NULL;
    }
    if (app->tab_count > 0 && app->active_tab >= 0 && app->active_tab < app->tab_count)
        app_active_to_slot(app);
    /* A clean document needs no recovery snapshot; an unsaved one keeps it so
     * the next start can offer the draft back. */
    if (app->recovery_dir[0]) {
        for (i = 0; i < app->tab_count; i++) {
            yamd_doc *doc = app_tab_doc(app, i);
            if (!doc) continue;
            if (app->tabs[i].snapshot_active && !doc->modified)
                app_snapshot_remove(app, app->recovery_dir, app->tabs[i].recovery_key);
        }
    }
    if (app->ws_job) {
        app->ws_job->cancelled = 1;
        app->ws_job = NULL;
    }
    app_upload_shutdown(app);
    app_export_shutdown(app);
    app_update_shutdown(app);
    if (app->wiki_index) {
        yamd_wiki_index_free(app->wiki_index);
        free(app->wiki_index);
        app->wiki_index = NULL;
    }
    free(app->bl_items);
    app->bl_items = NULL;
    if (app->backlinks) {
        yamd_backlink_index_destroy(app->backlinks);
        app->backlinks = NULL;
    }
    if (app->tasks) {
        void *user;
        (void)yamd_task_queue_wait_idle(app->tasks);
        while (yamd_task_queue_poll(app->tasks, &user)) {
            yamd_ws_job *job = (yamd_ws_job *)user;
            yamd_workspace_free(&job->scanned);
            free(job);
        }
        yamd_task_queue_free(app->tasks);
        app->tasks = NULL;
    }
    if (app->recovery_writer) {
        yamd_recovery_writer_free(app->recovery_writer);
        app->recovery_writer = NULL;
    }
    if (app->save_writer) {
        yamd_save_writer_free(app->save_writer);
        app->save_writer = NULL;
    }
    /* Drop the view's borrow before the shell's view is freed, then release
     * the faces after no layout can read them. */
    app_unload_view_fonts(app);
    /* The shell's view holds a picture in the window's context: free it while
     * the context is still alive. */
    yamd_shell_free(&app->shell);
    yamd_spell_free(app->spell);
    app->spell = NULL;
    yamd_workspace_free(&app->workspace);
    for (i = 0; i < app->tab_count && i < YAMD_APP_MAX_TABS; i++)
        yamd_doc_free(&app->tabs[i].doc);
    yamd_doc_free(&app->doc);
}

/* Microsoft YaHei is what the UI/source view already renders with (CUI loads
 * the same msyh.ttc through stb_truetype); the view uses it too now that the
 * sfnt reader extracts the first face of a collection. The plain TTFs remain
 * as fallbacks. The other platforms use the same idea. */
static const char *const k_view_font_candidates[] = {
#if defined(_WIN32)
    "C:/Windows/Fonts/msyh.ttc",
    "C:/Windows/Fonts/msyh.ttf",
    "C:/Windows/Fonts/simhei.ttf",
    "C:/Windows/Fonts/simkai.ttf",
    "C:/Windows/Fonts/arial.ttf",
#elif defined(__APPLE__)
    "/System/Library/Fonts/Supplemental/Arial.ttf",
    "/Library/Fonts/Arial.ttf",
#else
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
#endif
    NULL
};

/* Emoji code points are supplementary-plane glyphs Microsoft YaHei does not
 * cover. Segoe UI Symbol carries monochrome outlines for the emoji set (unlike
 * Segoe UI Emoji's COLR v1 base glyphs), so the document font chain can fall
 * back to it and rasterize them like any other glyph. */
/* Microsoft YaHei and the other default CJK candidates above do not carry
 * Hangul syllables or Jamo, so without a dedicated Korean face every Hangul
 * character falls through the whole chain. Prefer TrueType `glyf` faces (the
 * rasterizer and PDF subsetter both draw from `glyf`, not CFF). */
static const char *const k_view_korean_font_candidates[] = {
#if defined(_WIN32)
    "C:/Windows/Fonts/malgun.ttf",
    "C:/Windows/Fonts/gulim.ttc",
    "C:/Windows/Fonts/batang.ttc",
#elif defined(__APPLE__)
    "/System/Library/Fonts/AppleSDGothicNeo.ttc",
    "/System/Library/Fonts/Supplemental/AppleGothic.ttf",
#else
    "/usr/share/fonts/truetype/nanum/NanumGothic.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
#endif
    NULL
};

#if defined(_WIN32)
static const char *const k_view_emoji_font_candidates[] = {
    "C:/Windows/Fonts/seguisym.ttf",
    "C:/Windows/Fonts/seguiemj.ttf",
    NULL
};
#endif

static char g_view_font_path[1024];

/* Loads (or reloads) the reading view's faces for the chosen body-font id. A
 * non-default family is the primary face and the platform default stays behind
 * it as a fallback, so a Latin face still has CJK coverage; choosing a face
 * that disappeared from the machine falls back to the default. The new chain is
 * built before the old one is released, and the view only borrows the chain
 * after it is complete. */
const char *yamd_app_load_fonts(yamd_app *app) {
    char chosen_path[1024];
    char primary_path[1024];
    yamd_font_chain *chain;
    yamd_face *primary_face = NULL, *fallback_face = NULL, *korean_face = NULL, *emoji_face = NULL;
    const char *choice;
    int i, chosen_is_default = 0;

    if (!app) return NULL;
    choice = app->settings.font_family;
    if (app->view_fonts && strcmp(app->view_font_choice, choice) == 0) return "loaded";
    chosen_path[0] = '\0';
    if (choice[0]) {
        int ci = yamd_font_choice_index(choice);
        if (ci > 0 && yamd_font_choice_path(ci, chosen_path, sizeof chosen_path)) {
            for (i = 0; k_view_font_candidates[i]; i++)
                if (strcmp(k_view_font_candidates[i], chosen_path) == 0) chosen_is_default = 1;
        } else {
            chosen_path[0] = '\0';
        }
    }
    chain = yamd_font_chain_new();
    if (!chain) return app->view_fonts ? "loaded" : NULL;
    primary_path[0] = '\0';
    if (chosen_path[0]) {
        yamd_face_status status = YAMD_FACE_OK;
        yamd_face *face = NULL;
        if (yamd_face_load_file(chosen_path, &face, &status) == 0 && face) {
            if (yamd_font_chain_add(chain, face) == 0) {
                primary_face = face;
                snprintf(primary_path, sizeof primary_path, "%s", chosen_path);
            } else {
                yamd_face_free(face);
            }
        }
    }
    for (i = 0; k_view_font_candidates[i]; i++) {
        const char *path = k_view_font_candidates[i];
        yamd_face_status status = YAMD_FACE_OK;
        yamd_face *face = NULL;
        if (primary_face) {
            if (chosen_is_default || fallback_face) break;
            if (strcmp(path, primary_path) == 0) continue;
            if (yamd_face_load_file(path, &face, &status) != 0 || !face) continue;
            if (yamd_font_chain_add(chain, face) == 0) {
                fallback_face = face;
                break;
            }
            yamd_face_free(face);
            continue;
        }
        if (yamd_face_load_file(path, &face, &status) != 0 || !face) continue;
        if (yamd_font_chain_add(chain, face) == 0) {
            primary_face = face;
            snprintf(primary_path, sizeof primary_path, "%s", path);
            break;
        }
        yamd_face_free(face);
    }
    if (!primary_face) {
        yamd_font_chain_free(chain);
        return app->view_fonts ? "loaded" : NULL;
    }
    for (i = 0; k_view_korean_font_candidates[i]; i++) {
        const char *path = k_view_korean_font_candidates[i];
        yamd_face_status kst = YAMD_FACE_OK;
        yamd_face *kf = NULL;
        if (strcmp(path, primary_path) == 0) continue;
        if (yamd_face_load_file(path, &kf, &kst) != 0 || !kf) continue;
        if (!yamd_face_has_outlines(kf) || yamd_font_chain_add(chain, kf) != 0) {
            yamd_face_free(kf);
            continue;
        }
        korean_face = kf;
        break;
    }
#if defined(_WIN32)
    for (i = 0; k_view_emoji_font_candidates[i]; i++) {
        yamd_face_status est = YAMD_FACE_OK;
        yamd_face *ef = NULL;
        if (yamd_face_load_file(k_view_emoji_font_candidates[i], &ef, &est) != 0 || !ef)
            continue;
        if (yamd_font_chain_add(chain, ef) != 0) {
            yamd_face_free(ef);
            continue;
        }
        emoji_face = ef;
        break;
    }
#endif
    yamd_shell_set_fonts(&app->shell, chain);
    yamd_font_chain_free(app->view_fonts);
    yamd_face_free(app->view_emoji_face);
    yamd_face_free(app->view_korean_face);
    yamd_face_free(app->view_fallback_face);
    yamd_face_free(app->view_face);
    app->view_fonts = chain;
    app->view_face = primary_face;
    app->view_fallback_face = fallback_face;
    app->view_korean_face = korean_face;
    app->view_emoji_face = emoji_face;
    snprintf(app->view_font_choice, sizeof app->view_font_choice, "%s", choice);
    snprintf(g_view_font_path, sizeof g_view_font_path, "%s", primary_path);
    return g_view_font_path;
}

static void app_apply_image_settings(yamd_app *app) {
    yamd_doc_view_set_remote_images(&app->shell.view, yamd_app_remote_images_active(app));
    yamd_doc_view_set_image_cache_dir(&app->shell.view,
                                      app->settings.cache_dir[0] ? app->settings.cache_dir : NULL);
}

/* Applies the Preferences display, editor and Markdown settings to the
 * window: theme, body font size, status bar, code highlighting and strict
 * mode. Called after config.jsonc loads and after Preferences Save. */
static void app_apply_display_settings(yamd_app *app) {
    yamd_doc_view *view;
    char themes_dir[1024];
    if (!app) return;
    view = &app->shell.view;
    (void)yamd_app_load_fonts(app);
    app->shell.dark = app->settings.dark_mode != 0;
    app->shell.show_status_bar = app->settings.show_status_bar != 0;
    /* Theme files live beside config.jsonc in `themes/` (docs/04 §4.10.4).
     * Pointing the view at them also reloads the cascade on every Save. */
    themes_dir[0] = '\0';
    if (app->settings_path[0])
        (void)yamd_theme_dir_from_config(app->settings_path, themes_dir, sizeof themes_dir);
    yamd_doc_view_set_theme_files(view, themes_dir, app->settings.light_theme,
                                  app->settings.dark_theme);
    yamd_doc_view_set_theme(view, app->shell.dark ? YAMD_THEME_DARK : YAMD_THEME_LIGHT);
    yamd_doc_view_set_font_size(view, (double)app->settings.font_size);
    yamd_doc_view_set_content_width(view, (double)app->settings.content_width);
    yamd_doc_view_set_code_highlight(view, app->settings.code_highlight != 0);
    yamd_doc_view_set_code_line_numbers(view, app->settings.code_line_numbers != 0);
    yamd_doc_view_set_code_wrap(view, app->settings.code_wrap != 0);
    yamd_doc_view_set_markdown_strict(view, app->settings.markdown_strict != 0);
    yamd_doc_view_set_md_math(view, app->settings.markdown_inline_math != 0,
                              app->settings.math_paren != 0);
    yamd_doc_view_set_preserve_breaks_spaces(view, app->settings.edit_preserve_softbreak != 0,
                                             app->settings.edit_preserve_spaces != 0);
    app->shell.status_reading_wpm = app->settings.reading_wpm;
    app->shell.selection_toolbar_on = app->settings.selection_toolbar != 0;
    app->shell.doc_remote_images = yamd_app_remote_images_active(app);
    yamd_doc_view_set_remote_images(&app->shell.view, app->shell.doc_remote_images);
    yamd_recent_files_set_save_history(&app->recent, app->settings.recent_save_history);
}

/* Reloads the Hunspell dictionary chosen in Preferences and tells the reading
 * view whether to underline. The checker object stays at the same address so
 * the view's borrowed pointer never dangles across a reload. */
static void app_spell_sync(yamd_app *app, int report_error) {
    char err[256], learned[1200], dir[1024];
    int ok = 0;

    if (!app) return;
    if (!app->spell) app->spell = yamd_spell_new();
    err[0] = '\0';
    learned[0] = '\0';
    if (app->spell && app->settings.spell_dictionary[0]) {
        if (app->settings_path[0] &&
            yamd_image_path_dirname(app->settings_path, dir, sizeof dir) && dir[0])
            snprintf(learned, sizeof learned, "%s/spell-learned.txt", dir);
        ok = yamd_spell_load(app->spell, app->settings.spell_dictionary,
                             learned[0] ? learned : NULL, err, sizeof err);
        if (!ok) yamd_log_write(YAMD_LOG_WARN, "spell: %s", err);
    }
    app->spell_loaded = ok;
    if (!ok && report_error) {
        if (err[0]) snprintf(app->message, sizeof app->message, "%s", err);
        else if (app->settings.spell_check)
            snprintf(app->message, sizeof app->message, "%s",
                     YAMD_T("Choose a spelling dictionary in Preferences"));
    }
    yamd_doc_view_set_spell_checker(&app->shell.view, app->spell,
                                    (app->settings.spell_check && ok) ? 1 : 0);
}

/* The default line ending for a document with no bytes from disk yet (Editor
 * page, default_eol). Existing files keep the style read from them. */
static void app_apply_new_doc_eol(yamd_app *app, yamd_doc *doc) {
    if (!app || !doc) return;
    if (app->settings.default_eol == YAMD_DEFAULT_EOL_CRLF) doc->eol = YAMD_EOL_CRLF;
    else if (app->settings.default_eol == YAMD_DEFAULT_EOL_CR) doc->eol = YAMD_EOL_CR;
    else doc->eol = YAMD_EOL_LF;
}

/* Drops the active recovery snapshot (after a successful save, reload or New)
 * and forgets the schedule for the current dirty episode. */
static void app_recovery_clear(yamd_app *app, int remove_file) {
    if (remove_file && app->snapshot_active && app->recovery_dir[0])
        app_snapshot_remove(app, app->recovery_dir, app->recovery_key);
    app->snapshot_active = 0;
    app->snapshot_armed = 0;
}

/* Applies a recovery snapshot's bytes, path and metadata to a document. The
 * document is marked modified so the title and the next save treat it as a
 * working copy the user still has to commit. */
static int app_snapshot_apply(yamd_doc *doc, const yamd_recovery_snapshot *snap) {
    const char *use_path;
    size_t len;
    const char *text;
    size_t caret, anchor;

    if (!yamd_doc_set_text(doc, snap->text, snap->text_len)) return 0;
    use_path = snap->path && snap->path[0] ? snap->path : NULL;
    if (!yamd_doc_set_path(doc, use_path)) return 0;
    doc->encoding = snap->encoding;
    doc->bom = snap->bom;
    doc->eol = snap->eol;
    len = doc->len;
    text = yamd_doc_text(doc);
    caret = snap->caret > len ? len : snap->caret;
    anchor = snap->anchor > len ? len : snap->anchor;
    while (caret > 0 && !yamd_grapheme_is_boundary(text, len, caret)) caret--;
    while (anchor > 0 && !yamd_grapheme_is_boundary(text, len, anchor)) anchor--;
    doc->caret = caret;
    doc->anchor = anchor;
    doc->modified = 1;
    return 1;
}

/* Restores a snapshot found in the recovery directory. The document opens
 * with the original path (or untitled), modified and marked as recovered so
 * the title says so and the user decides whether to save. */
static int app_try_recover(yamd_app *app, const char *path) {
    yamd_recovery_snapshot snap;
    const char *base;

    if (!app->recovery_dir[0]) return 0;
    if (!yamd_recovery_find(app->recovery_dir, path, &snap)) return 0;
    if (!app_snapshot_apply(&app->doc, &snap)) {
        yamd_recovery_snapshot_free(&snap);
        return 0;
    }
    app->recovered = 1;
    app->snapshot_active = 1;
    app->snapshot_armed = 1;
    app->snapshot_next_at = yamd_clock_now() + 10.0;
    app->autosave_armed = 0;
    snprintf(app->recovery_key, sizeof app->recovery_key, "%s", snap.path ? snap.path : "");
    base = app->doc.path ? yamd_file_base_name(app->doc.path) : YAMD_T("Untitled");
    snprintf(app->message, sizeof app->message, YAMD_T("Recovered unsaved changes for %.200s"), base);
    yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
    yamd_recovery_snapshot_free(&snap);
    yamd_app_title(app);
    return 1;
}

/* Appends a recovered untitled draft as a new tab when a session restored
 * named tabs but an unsaved untitled tab's snapshot is also waiting. */
static int app_append_untitled_recovery(yamd_app *app) {
    yamd_recovery_snapshot snap;
    yamd_app_tab *t;
    int idx;

    if (!app || !app->recovery_dir[0]) return 0;
    if (app->tab_count < 0 || app->tab_count >= YAMD_APP_MAX_TABS) return 0;
    if (!yamd_recovery_find_untitled(app->recovery_dir, &snap)) return 0;
    idx = app->tab_count;
    t = &app->tabs[idx];
    memset(t, 0, sizeof *t);
    yamd_doc_init(&t->doc);
    if (!app_snapshot_apply(&t->doc, &snap)) {
        yamd_doc_free(&t->doc);
        memset(t, 0, sizeof *t);
        yamd_recovery_snapshot_free(&snap);
        return 0;
    }
    yamd_recovery_snapshot_free(&snap);
    t->id = ++app->next_tab_id;
    t->recovered = 1;
    t->snapshot_active = 1;
    t->snapshot_armed = 1;
    t->snapshot_next_at = yamd_clock_now() + 10.0;
    t->autosave_armed = 0;
    t->autosave_next_at = 0.0;
    t->recovery_key[0] = '\0';
    app->tab_count = idx + 1;
    return yamd_app_select_tab(app, idx);
}

/* Applies the active tab's stored scroll offset to the view that is about to
 * paint it. The caret's first follow is marked done so a restored offset is
 * not overridden by a caret that happens to sit at the top of the document;
 * an actual caret movement resumes the follow. */
static void app_apply_tab_scroll(yamd_app *app) {
    const yamd_app_tab *t;
    if (!app || app->active_tab < 0 || app->active_tab >= app->tab_count) return;
    t = &app->tabs[app->active_tab];
    /* The active document's address never changes when tabs swap contents, so
     * forget the old parse explicitly rather than letting identical revision
     * counters reuse it. */
    yamd_doc_view_invalidate(&app->shell.view);
    if (app->shell.render) {
        (void)yamd_doc_view_sync(&app->shell.view, &app->doc);
        (void)yamd_doc_view_scroll_to(&app->shell.view, t->view_scroll);
        app->shell.view.have_followed = 1;
        app->shell.view.followed_caret = app->doc.caret;
        app->shell.view.follow = 1;
    } else {
        app->shell.editor.scroll_y = (float)t->editor_scroll;
        app->shell.editor.fitted = 1;
        app->shell.editor.fitted_caret = app->doc.caret;
    }
}

int yamd_app_select_tab(yamd_app *app, int index) {
    yamd_app_tab *cur, *dst;
    yamd_doc old_active, empty;

    if (!app || index < 0 || index >= app->tab_count ||
        app->active_tab < 0 || app->active_tab >= app->tab_count)
        return 0;
    app->shell.canvas_focus_pending = 1;
    if (index == app->active_tab) return 1;
    app_active_to_slot(app);
    cur = &app->tabs[app->active_tab];
    dst = &app->tabs[index];
    old_active = app->doc;
    empty = cur->doc;      /* the active slot holds the empty placeholder */
    app->doc = dst->doc;   /* the target becomes the active document */
    cur->doc = old_active; /* the old active goes to its own slot */
    dst->doc = empty;      /* the new active slot holds the placeholder */
    app->active_tab = index;
    app_slot_to_active(app);
    app_apply_tab_scroll(app);
    yamd_app_title(app);
    return 1;
}

int yamd_app_move_tab(yamd_app *app, int from, int to) {
    yamd_app_tab moved;
    int i;

    if (!app || from < 0 || to < 0 || from >= app->tab_count || to >= app->tab_count)
        return 0;
    if (from == to) return 1;
    app_active_to_slot(app);
    moved = app->tabs[from];
    if (from < to) {
        for (i = from; i < to; i++) app->tabs[i] = app->tabs[i + 1];
    } else {
        for (i = from; i > to; i--) app->tabs[i] = app->tabs[i - 1];
    }
    app->tabs[to] = moved;
    /* The active slot holds the placeholder doc and the active metadata; it
     * moves like any other slot, and app->doc keeps holding the active text. */
    if (app->active_tab == from)
        app->active_tab = to;
    else if (from < to && app->active_tab > from && app->active_tab <= to)
        app->active_tab--;
    else if (from > to && app->active_tab >= to && app->active_tab < from)
        app->active_tab++;
    app_slot_to_active(app);
    return 1;
}

int yamd_app_tab_count(const yamd_app *app) { return app ? app->tab_count : 0; }

int yamd_app_active_tab(const yamd_app *app) { return app ? app->active_tab : -1; }

static void app_tab_slot_reset(yamd_app_tab *t) {
    unsigned id = t->id;
    yamd_doc_free(&t->doc);
    memset(t, 0, sizeof *t);
    yamd_doc_init(&t->doc);
    t->id = id;
}

/* Same file path for opening de-duplication: separators are treated alike and
 * Windows paths compare case-insensitively, so a path from the workspace walk
 * (built from the folder's separator style) still matches the tab opened from
 * a mixed-separator command line path. */
static int app_same_path(const char *a, const char *b) {
    /* UTF-8 wide-character normalization (FR-MD-026): no ANSI code page
     * round-trip, so Chinese paths compare without mojibake. */
    return yamd_path_same_file_utf8(a, b);
}

/* Converts a supported import file into Markdown in `doc` (FR-IO-006). The
 * imported document has content but no path, so a later Save cannot overwrite
 * the source format; it needs Save As. Returns 1 on success, 0 on failure with
 * a message in `err`. */
static int app_import_into_doc(yamd_doc *doc, const char *path, char *err, size_t cap) {
    char *md = NULL;
    size_t len = 0;
    if (!yamd_import_file(path, &md, &len, err, cap)) return 0;
    if (!yamd_doc_set_text(doc, md ? md : "", len)) {
        free(md);
        snprintf(err, cap, YAMD_T("cannot import %s"), path);
        return 0;
    }
    free(md);
    (void)yamd_doc_set_path(doc, NULL);
    doc->modified = 1;
    doc->file_readonly = 0;
    doc->readonly_user = 0;
    return 1;
}

static void app_record_recent(yamd_app *app, const char *path) {
    if (!app || !path || !path[0]) return;
    if (!yamd_recent_files_add(&app->recent, path)) return;
    if (yamd_recent_files_serialize(&app->recent, app->settings.recent_files_json,
                                    sizeof app->settings.recent_files_json) &&
        app->settings_path[0]) {
        (void)yamd_settings_save(&app->settings, app->settings_path);
    }
#if defined(_WIN32)
    {
        wchar_t wpath[1024];
        if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1024) > 0)
            SHAddToRecentDocs(SHARD_PATHW, wpath);
    }
#endif
}

int yamd_app_open(yamd_app *app, const char *path) {
    char err[256];
    int i, idx;
    yamd_app_tab *nt;

    if (!app) return 0;
    if (path && path[0]) {
        for (i = 0; i < app->tab_count; i++) {
            yamd_doc *d = app_tab_doc(app, i);
            if (d && d->path && app_same_path(d->path, path))
                return yamd_app_select_tab(app, i);
        }
    }
    if (app->tab_count >= YAMD_APP_MAX_TABS) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("too many open tabs"));
        return 0;
    }
    idx = app->tab_count;
    nt = &app->tabs[idx];
    app_tab_slot_reset(nt);
    nt->id = ++app->next_tab_id;
    nt->recovery_key[0] = '\0';
    if (path && path[0] && yamd_import_format_for_path(path) != YAMD_IMPORT_NONE) {
        if (!app_import_into_doc(&nt->doc, path, err, sizeof err)) {
            app_tab_slot_reset(nt);
            snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
            yamd_log_write(YAMD_LOG_WARN, "%s", err);
            return 0;
        }
        app->tab_count = idx + 1;
        (void)yamd_app_select_tab(app, idx);
        snprintf(app->message, sizeof app->message, YAMD_T("Imported %s"),
                 yamd_file_base_name(path));
        app_record_recent(app, app->doc.path ? app->doc.path : path);
        return 1;
    }
    if (path && path[0]) {
        if (!yamd_file_open(&nt->doc, path, err, sizeof err)) {
            /* A path that does not exist starts a new document there: docs/06
             * TC-FILE-015. The path is kept so that Save writes it. */
            if (!yamd_doc_set_path(&nt->doc, path)) {
                app_tab_slot_reset(nt);
                snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
                return 0;
            }
            app_apply_new_doc_eol(app, &nt->doc);
            snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
            yamd_log_write(YAMD_LOG_WARN, "%s", err);
        } else {
            app->message[0] = '\0';
        }
    } else {
        app_apply_new_doc_eol(app, &nt->doc);
        app->message[0] = '\0';
    }
    app->tab_count = idx + 1;
    {
        int sel_ok = yamd_app_select_tab(app, idx);
        if (sel_ok && path && path[0])
            app_record_recent(app, app->doc.path ? app->doc.path : path);
        return sel_ok;
    }
}

/* Pushes a closed tab's path for Reopen closed tab (newest last); duplicates
 * stay so closing the same file twice needs two reopens. */
static void app_record_closed(yamd_app *app, const char *path) {
    int i;
    if (!app || !path || !path[0]) return;
    if (app->closed_count >= YAMD_APP_MAX_CLOSED) {
        for (i = 1; i < app->closed_count; i++)
            memcpy(app->closed_paths[i - 1], app->closed_paths[i],
                   sizeof app->closed_paths[0]);
        app->closed_count--;
    }
    snprintf(app->closed_paths[app->closed_count], sizeof app->closed_paths[0], "%s",
             path);
    app->closed_count++;
}

/* Removes a non-active slot, its document and its recovery snapshot; the
 * active index follows the slots that shifted left of it. */
static void app_remove_inactive_tab(yamd_app *app, int index) {
    yamd_app_tab *t = &app->tabs[index];
    int i;

    if (t->doc.path && t->doc.path[0]) app_record_closed(app, t->doc.path);
    if (t->snapshot_active && app->recovery_dir[0])
        app_snapshot_remove(app, app->recovery_dir, t->recovery_key);
    yamd_doc_free(&t->doc);
    for (i = index; i + 1 < app->tab_count; i++) app->tabs[i] = app->tabs[i + 1];
    app->tab_count--;
    memset(&app->tabs[app->tab_count], 0, sizeof app->tabs[0]);
    if (index < app->active_tab) app->active_tab--;
}

/* Closes a tab immediately. The app always keeps at least one tab: closing
 * the last one replaces it with a fresh untitled document. */
static void app_close_tab_now(yamd_app *app, int index) {
    if (!app || index < 0 || index >= app->tab_count) return;
    app_active_to_slot(app);
    if (index != app->active_tab) {
        app_remove_inactive_tab(app, index);
        yamd_app_title(app);
        return;
    }
    if (app->tab_count == 1) {
        yamd_app_tab *t = &app->tabs[0];
        unsigned old_rev = app->doc.revision;
        unsigned id = t->id;

        if (t->snapshot_active && app->recovery_dir[0])
            app_snapshot_remove(app, app->recovery_dir, t->recovery_key);
        if (app->doc.path && app->doc.path[0]) app_record_closed(app, app->doc.path);
        yamd_doc_free(&app->doc);
        yamd_doc_init(&app->doc);
        app->doc.revision = old_rev + 1;
        yamd_doc_free(&t->doc);
        memset(t, 0, sizeof *t);
        yamd_doc_init(&t->doc);
        t->id = id;
        app->tab_count = 1;
        app->active_tab = 0;
        app->recovery_key[0] = '\0';
        app->snapshot_active = 0;
        app->snapshot_armed = 0;
        app->snapshot_next_at = 0.0;
        app->autosave_armed = 0;
        app->autosave_next_at = 0.0;
        app->external_check_armed = 0;
        app->external_check_at = 0.0;
        app->recovered = 0;
        app->close_pending_tab = -1;
        app->shell.canvas_focus_pending = 1;
        app_apply_tab_scroll(app);
        yamd_app_title(app);
        return;
    }
    {
        int next = (index + 1 < app->tab_count) ? index + 1 : index - 1;
        (void)yamd_app_select_tab(app, next);
        app_remove_inactive_tab(app, index);
        yamd_app_title(app);
    }
}

int yamd_app_request_close_tab(yamd_app *app, int index) {
    yamd_doc *doc;
    if (!app || index < 0 || index >= app->tab_count) return 0;
    doc = app_tab_doc(app, index);
    if (doc && doc->modified) {
        app->close_for_quit = 0;
        app->shell.close_prompt_for_window = 0;
        app->shell.close_prompt_open = true;
        app->shell.close_choice = YAMD_CLOSE_NONE;
        app->close_pending_tab = index;
        return 0;
    }
    app->close_pending_tab = -1;
    app_close_tab_now(app, index);
    return 1;
}

/* Saves a specific tab before closing it (the close prompt's Save choice).
 * A tab with no path yet or a failed save stays open with the reason in the
 * status message. */
static int app_save_tab_for_close(yamd_app *app, int index) {
    char err[256];
    yamd_doc *doc;
    yamd_app_tab *t;

    if (!app || index < 0 || index >= app->tab_count) return 0;
    app_active_to_slot(app);
    doc = app_tab_doc(app, index);
    t = &app->tabs[index];
    if (!doc->path) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("the document has no path yet"));
        return 0;
    }
    if (!yamd_file_save(doc, err, sizeof err)) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
        yamd_log_write(YAMD_LOG_ERROR, "%s", err);
        return 0;
    }
    if (t->snapshot_active && app->recovery_dir[0])
        app_snapshot_remove(app, app->recovery_dir, t->recovery_key);
    t->snapshot_active = 0;
    t->snapshot_armed = 0;
    t->autosave_armed = 0;
    t->recovered = 0;
    if (index == app->active_tab) {
        app_slot_to_active(app);
        yamd_app_title(app);
    }
    return 1;
}

static void app_open_save_as_dialog(yamd_app *app) {
    char dir[1024];
    const char *d = NULL;
    const char *name = app->doc.path ? yamd_file_base_name(app->doc.path) : YAMD_T("Untitled.md");

    dir[0] = '\0';
    if (app->doc.path && app->doc.path[0]) {
        if (yamd_workspace_root_from_document(app->doc.path, dir, sizeof dir)) d = dir;
    } else if (app->workspace.root[0]) {
        snprintf(dir, sizeof dir, "%s", app->workspace.root);
        d = dir;
    }
    if (!d) d = ".";
    snprintf(app->shell.save_as_picker_start, sizeof app->shell.save_as_picker_start, "%s", d);
    snprintf(app->shell.save_as_picker_name, sizeof app->shell.save_as_picker_name, "%s", name);
    app->shell.save_as_picker_open = true;
}

/* Clears a discarded tab's recovery snapshot and dirty flag so neither closing
 * it nor later freeing the app offers the abandoned edits again. */
static void app_discard_tab_for_close(yamd_app *app, int index) {
    yamd_doc *doc = app_tab_doc(app, index);
    yamd_app_tab *t;
    if (!doc || index < 0 || index >= app->tab_count) return;
    app_active_to_slot(app);
    t = &app->tabs[index];
    if (t->snapshot_active && app->recovery_dir[0])
        app_snapshot_remove(app, app->recovery_dir, t->recovery_key);
    t->snapshot_active = 0;
    t->snapshot_armed = 0;
    t->autosave_armed = 0;
    if (index == app->active_tab) {
        app->snapshot_active = 0;
        app->snapshot_armed = 0;
        app->autosave_armed = 0;
    }
    doc->modified = 0;
}

static void app_quit_step(yamd_app *app) {
    app->quit_requested = 0;
    while (app->quit_cursor < app->tab_count) {
        int i = app->quit_cursor++;
        yamd_doc *doc = app_tab_doc(app, i);
        if (!doc || !doc->modified) continue;
        if (i != app->active_tab) (void)yamd_app_select_tab(app, i);
        app->close_pending_tab = i;
        app->close_for_quit = 1;
        app->shell.close_prompt_for_window = 1;
        app->shell.close_choice = YAMD_CLOSE_NONE;
        app->shell.close_prompt_open = true;
        return;
    }
    app->close_for_quit = 0;
    app->close_pending_tab = -1;
    app->shell.close_prompt_for_window = 0;
    (void)yamd_app_save_session(app);
    app->quit = 1;
}

int yamd_app_request_quit(yamd_app *app) {
    if (!app || app->quit) return 0;
    if (app->shell.close_prompt_open || app->shell.save_as_picker_open) return 0;
    app->quit_cursor = 0;
    app->close_save_after_index = -1;
    app->close_save_was_quit = 0;
    app_quit_step(app);
    return 1;
}

static bool app_shell_save_as_confirm(void *user, const char *path, char *err, size_t err_cap) {
    yamd_app *app = (yamd_app *)user;
    int ok;
    if (!app) return false;
    ok = yamd_app_save_as(app, path);
    if (!ok && err && err_cap > 0)
        snprintf(err, err_cap, "%s",
                 app->message[0] ? app->message : YAMD_T("Cannot write file"));
    return ok != 0;
}

static bool app_shell_open_confirm(void *user, const char *path, char *err, size_t err_cap) {
    yamd_app *app = (yamd_app *)user;
    int ok;
    if (!app) return false;
    if (!app_path_exists(path)) {
        if (err && err_cap > 0) snprintf(err, err_cap, "%s", YAMD_T("File not found"));
        return false;
    }
    ok = yamd_app_open(app, path);
    if (!ok && err && err_cap > 0)
        snprintf(err, err_cap, "%s",
                 app->message[0] ? app->message : YAMD_T("Operation failed"));
    return ok != 0;
}

static void app_apply_close_choice(yamd_app *app, yamd_close_choice choice) {
    int index = app->close_pending_tab;
    int was_quit = app->close_for_quit;
    app->close_pending_tab = -1;
    app->close_for_quit = 0;
    app->shell.close_prompt_open = false;
    app->shell.close_prompt_for_window = 0;
    if (index < 0 || index >= app->tab_count) {
        if (was_quit) app->quit_requested = 0;
        return;
    }
    if (choice == YAMD_CLOSE_SAVE) {
        yamd_doc *doc = app_tab_doc(app, index);
        if (doc && !doc->path) {
            if (index != app->active_tab) (void)yamd_app_select_tab(app, index);
            app_open_save_as_dialog(app);
            app->close_save_after_index = index;
            app->close_save_was_quit = was_quit;
            return;
        }
        if (!app_save_tab_for_close(app, index)) return;
    } else if (choice == YAMD_CLOSE_DISCARD) {
        app_discard_tab_for_close(app, index);
        if (was_quit) {
            app_quit_step(app);
            return;
        }
        app_close_tab_now(app, index);
        return;
    } else {
        return;
    }
    if (was_quit) app_quit_step(app);
    else app_close_tab_now(app, index);
}

/* Builds the session snapshot: the tabs that have a path (in tab order),
 * which of them is active, each tab's view offsets, and the window/sidebar
 * state. The caller frees it with yamd_session_free. */
static int app_session_build(yamd_app *app, yamd_session *sess) {
    int i, out = 0, active_out = 0;

    memset(sess, 0, sizeof *sess);
    app_active_to_slot(app);
    sess->tabs = (yamd_session_tab *)calloc(
        (size_t)(app->tab_count > 0 ? app->tab_count : 1), sizeof *sess->tabs);
    if (!sess->tabs) return 0;
    for (i = 0; i < app->tab_count; i++) {
        yamd_doc *doc = app_tab_doc(app, i);
        yamd_app_tab *t = &app->tabs[i];
        size_t len;
        char *copy;
        if (!doc || !doc->path || !doc->path[0]) continue;
        len = strlen(doc->path);
        copy = (char *)malloc(len + 1);
        if (!copy) {
            yamd_session_free(sess);
            return 0;
        }
        memcpy(copy, doc->path, len + 1);
        sess->tabs[out].path = copy;
        sess->tabs[out].view_scroll = t->view_scroll;
        sess->tabs[out].editor_scroll = t->editor_scroll;
        if (i == app->active_tab) active_out = out;
        out++;
    }
    sess->tab_count = out;
    sess->active = active_out;
    sess->window.valid = app->window.valid;
    sess->window.x = app->window.x;
    sess->window.y = app->window.y;
    sess->window.width = app->window.width;
    sess->window.height = app->window.height;
    sess->window.maximized = app->window.maximized;
    sess->window.has_position = app->window.has_position;
    sess->sidebar.visible = app->sidebar.visible;
    sess->sidebar.ratio = app->sidebar.ratio;
    sess->sidebar.panel = app->sidebar.panel;
    sess->sidebar.outline_flat = app->sidebar.outline_flat ? 1 : 0;
    return 1;
}

/* A signature of everything the session file records. Comparing it each frame
 * catches tab opens/closes/moves/selection, view scrolling, window placement
 * changes and sidebar edits without serializing the file. */
static void app_sig_bytes(uint64_t *h, const void *data, size_t len) {
    const unsigned char *b = (const unsigned char *)data;
    size_t i;
    for (i = 0; i < len; i++) {
        *h ^= (uint64_t)b[i];
        *h *= 1099511628211ull;
    }
}

static uint64_t app_session_signature(yamd_app *app) {
    uint64_t h = 1469598103934665603ull;
    int i, out = 0, active_out = 0;

    for (i = 0; i < app->tab_count; i++) {
        yamd_doc *doc = app_tab_doc(app, i);
        double view_scroll;
        float editor_scroll;
        uint32_t bits32;
        uint64_t bits64;
        if (!doc || !doc->path || !doc->path[0]) continue;
        app_sig_bytes(&h, doc->path, strlen(doc->path) + 1);
        view_scroll = i == app->active_tab ? app->shell.view.requested_scroll
                                           : app->tabs[i].view_scroll;
        editor_scroll = i == app->active_tab ? app->shell.editor.scroll_y
                                             : app->tabs[i].editor_scroll;
        memcpy(&bits64, &view_scroll, sizeof bits64);
        memcpy(&bits32, &editor_scroll, sizeof bits32);
        app_sig_bytes(&h, &bits64, sizeof bits64);
        app_sig_bytes(&h, &bits32, sizeof bits32);
        if (i == app->active_tab) active_out = out;
        out++;
    }
    app_sig_bytes(&h, &out, sizeof out);
    app_sig_bytes(&h, &active_out, sizeof active_out);
    app_sig_bytes(&h, &app->window.valid, sizeof app->window.valid);
    app_sig_bytes(&h, &app->window.x, sizeof app->window.x);
    app_sig_bytes(&h, &app->window.y, sizeof app->window.y);
    app_sig_bytes(&h, &app->window.width, sizeof app->window.width);
    app_sig_bytes(&h, &app->window.height, sizeof app->window.height);
    app_sig_bytes(&h, &app->window.maximized, sizeof app->window.maximized);
    app_sig_bytes(&h, &app->window.has_position, sizeof app->window.has_position);
    app_sig_bytes(&h, &app->sidebar.visible, sizeof app->sidebar.visible);
    {
        uint32_t rbits;
        memcpy(&rbits, &app->sidebar.ratio, sizeof rbits);
        app_sig_bytes(&h, &rbits, sizeof rbits);
    }
    app_sig_bytes(&h, &app->sidebar.panel, sizeof app->sidebar.panel);
    app_sig_bytes(&h, &app->sidebar.outline_flat, sizeof app->sidebar.outline_flat);
    return h;
}

static int app_session_mark_clean(yamd_app *app) {
    app->session_seen = 1;
    app->session_sig = app_session_signature(app);
    app->session_dirty = 0;
    return 1;
}

/* Queues the current snapshot to the background writer. Falls back to a
 * synchronous write only when the writer thread could not be created. */
static void app_session_dispatch_async(yamd_app *app) {
    yamd_session sess;
    char err[256];

    if (!app_session_build(app, &sess)) {
        yamd_log_write(YAMD_LOG_WARN, "session: out of memory");
        return;
    }
    if (!app->session_writer) app->session_writer = yamd_session_writer_new();
    if (app->session_writer) {
        if (!yamd_session_writer_submit(app->session_writer, app->session_path, &sess, err,
                                        sizeof err))
            yamd_log_write(YAMD_LOG_WARN, "session: %s", err);
    } else if (!yamd_session_write(app->session_path, &sess, err, sizeof err)) {
        yamd_log_write(YAMD_LOG_WARN, "session: %s", err);
    }
    yamd_session_free(&sess);
}

/* The frame's session tick: detect a change (restarting the delay), and once
 * changes have been quiet for two seconds hand the latest snapshot to the
 * writer thread. Nothing blocks the frame on disk I/O. */
static void app_session_tick(yamd_app *app) {
    double now;
    uint64_t sig;
    char err[256];

    if (!app || !app->started || !app->session_path[0]) return;
    if (!app->settings.restore_session) return;
    if (app->session_writer &&
        yamd_session_writer_take_error(app->session_writer, err, sizeof err))
        yamd_log_write(YAMD_LOG_WARN, "session write: %s", err);
    now = yamd_clock_now();
    sig = app_session_signature(app);
    if (!app->session_seen) {
        app->session_seen = 1;
        app->session_sig = sig;
        return;
    }
    if (sig != app->session_sig) {
        app->session_sig = sig;
        app->session_dirty = 1;
        app->session_due_at = now + 2.0;
    }
    if (app->session_dirty && now >= app->session_due_at) {
        app->session_dirty = 0;
        app_session_dispatch_async(app);
    }
}

void yamd_app_set_window_spawner(yamd_app *app, yamd_window_spawn_fn fn, void *user) {
    if (!app) return;
    app->window_spawn = fn;
    app->window_spawn_user = fn ? user : NULL;
}

void yamd_app_set_reveal_launcher(yamd_app *app, yamd_reveal_fn fn, void *user) {
    if (!app) return;
    app->reveal_fn = fn;
    app->reveal_user = fn ? user : NULL;
}

/* Starts a second window, optionally opening `path` (FR-FILE-012 "Open in new
 * window", FR-FILE-016 New window). */
int yamd_app_open_in_new_window(yamd_app *app, const char *path) {
    char err[256];
    int ok;
    const char *p = path && path[0] ? path : NULL;
    if (!app) return 0;
    err[0] = '\0';
    if (app->window_spawn)
        ok = app->window_spawn(app->window_spawn_user, p, err, sizeof err);
    else
        ok = yamd_process_spawn_window(p, err, sizeof err);
    if (!ok) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                 err[0] ? err : YAMD_T("cannot open a new window"));
        yamd_log_write(YAMD_LOG_ERROR, "%s", app->message);
        return 0;
    }
    snprintf(app->message, sizeof app->message, "%s", YAMD_T("Opened a new window"));
    return 1;
}

int yamd_app_reveal_in_file_manager(yamd_app *app, const char *path) {
    char err[256];
    int ok;
    const char *p = path && path[0] ? path : (app->doc.path ? app->doc.path : NULL);
    if (!app) return 0;
    if (!p) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Select a file first"));
        return 0;
    }
    err[0] = '\0';
    if (app->reveal_fn)
        ok = app->reveal_fn(app->reveal_user, p, err, sizeof err);
    else
        ok = yamd_process_reveal(p, err, sizeof err);
    if (!ok) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                 err[0] ? err : YAMD_T("cannot open the file manager"));
        yamd_log_write(YAMD_LOG_ERROR, "%s", app->message);
        return 0;
    }
    snprintf(app->message, sizeof app->message, "%s", YAMD_T("Opened in the file manager"));
    return 1;
}

static void app_select_file(yamd_app *app, const char *path) {
    snprintf(app->shell.file_selected_path, sizeof app->shell.file_selected_path, "%s",
             path ? path : "");
}

/* An open document follows its file when the entry is renamed or moved, so a
 * later Save writes the new path (all tabs with that path follow). */
static void app_rename_open_docs(yamd_app *app, const char *from, const char *to) {
    int i;
    for (i = 0; i < app->tab_count; i++) {
        yamd_doc *doc = i == app->active_tab ? &app->doc : &app->tabs[i].doc;
        if (!doc->path || !app_same_path(doc->path, from)) continue;
        if (!yamd_doc_set_path(doc, to)) continue;
        snprintf(app->tabs[i].recovery_key, sizeof app->tabs[i].recovery_key, "%s", to);
        if (i == app->active_tab) {
            snprintf(app->recovery_key, sizeof app->recovery_key, "%s", to);
            yamd_app_title(app);
        }
    }
}

static void app_workspace_after_op(yamd_app *app) {
    if (app->workspace.root[0]) app_workspace_submit_scan(app);
}

int yamd_app_fs_operation(yamd_app *app, yamd_fsop_kind kind, const char *target,
                          const char *name) {
    char err[256], out[1024];
    const char *path = target && target[0] ? target : NULL;
    int ok = 0;

    if (!app) return 0;
    err[0] = '\0';
    out[0] = '\0';
    switch (kind) {
    case YAMD_FSOP_NEW_FILE:
    case YAMD_FSOP_NEW_FOLDER: {
        const char *dir = path ? path : app->workspace.root;
        if (!dir || !dir[0]) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("No folder open"));
            return 0;
        }
        ok = kind == YAMD_FSOP_NEW_FILE
                 ? yamd_fileop_new_file(dir, name, out, sizeof out, err, sizeof err)
                 : yamd_fileop_new_folder(dir, name, out, sizeof out, err, sizeof err);
        if (ok) {
            app->fs_undo.valid = 1;
            app->fs_undo.kind = kind;
            app->fs_undo.from[0] = '\0';
            snprintf(app->fs_undo.to, sizeof app->fs_undo.to, "%s", out);
            app_select_file(app, out);
            snprintf(app->message, sizeof app->message, YAMD_T("Created %s"), yamd_file_base_name(out));
        }
        break;
    }
    case YAMD_FSOP_RENAME:
        if (!path) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Select a file first"));
            return 0;
        }
        ok = yamd_fileop_rename(path, name, out, sizeof out, err, sizeof err);
        if (ok) {
            app->fs_undo.valid = 1;
            app->fs_undo.kind = kind;
            snprintf(app->fs_undo.from, sizeof app->fs_undo.from, "%s", path);
            snprintf(app->fs_undo.to, sizeof app->fs_undo.to, "%s", out);
            app_rename_open_docs(app, path, out);
            (void)yamd_app_update_image_refs(app, path, out);
            app_select_file(app, out);
            snprintf(app->message, sizeof app->message, YAMD_T("Renamed to %s"),
                     yamd_file_base_name(out));
        }
        break;
    case YAMD_FSOP_DUPLICATE:
        if (!path) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Select a file first"));
            return 0;
        }
        ok = yamd_fileop_duplicate(path, out, sizeof out, err, sizeof err);
        if (ok) {
            app->fs_undo.valid = 1;
            app->fs_undo.kind = kind;
            app->fs_undo.from[0] = '\0';
            snprintf(app->fs_undo.to, sizeof app->fs_undo.to, "%s", out);
            app_select_file(app, out);
            snprintf(app->message, sizeof app->message, YAMD_T("Duplicated as %s"),
                     yamd_file_base_name(out));
        }
        break;
    case YAMD_FSOP_TRASH:
        if (!path) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Select a file first"));
            return 0;
        }
        ok = yamd_fileop_trash(path, app->trash_dir, out, sizeof out, err, sizeof err);
        if (ok) {
            app->fs_undo.valid = 1;
            app->fs_undo.kind = kind;
            snprintf(app->fs_undo.from, sizeof app->fs_undo.from, "%s", path);
            snprintf(app->fs_undo.to, sizeof app->fs_undo.to, "%s", out);
            (void)yamd_app_update_image_refs(app, path, out);
            app_select_file(app, "");
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Moved to Trash"));
        }
        break;
    case YAMD_FSOP_COPY_PATH:
        if (!path) path = app->doc.path;
        if (!path) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Select a file first"));
            return 0;
        }
        if (!app->ui) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("clipboard is unavailable"));
            return 0;
        }
        yamd_ui_clipboard_set(app->ui, path);
        app_select_file(app, path);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Copied path"));
        return 1;
    case YAMD_FSOP_REVEAL:
        if (!path) path = app->doc.path;
        if (!path) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Select a file first"));
            return 0;
        }
        return yamd_app_reveal_in_file_manager(app, path);
    case YAMD_FSOP_NEW_WINDOW:
        if (!path) path = app->doc.path;
        return yamd_app_open_in_new_window(app, path);
    case YAMD_FSOP_UNDO:
        return yamd_app_fs_undo(app);
    default:
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("unknown file operation"));
        return 0;
    }
    if (!ok) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                 err[0] ? err : YAMD_T("file operation failed"));
        yamd_log_write(YAMD_LOG_ERROR, "%s", app->message);
        return 0;
    }
    app_workspace_after_op(app);
    return 1;
}

int yamd_app_fs_undo(yamd_app *app) {
    char err[256];
    int ok = 0;
    if (!app) return 0;
    if (!app->fs_undo.valid) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("nothing to undo"));
        return 0;
    }
    err[0] = '\0';
    switch (app->fs_undo.kind) {
    case YAMD_FSOP_NEW_FILE:
    case YAMD_FSOP_NEW_FOLDER:
    case YAMD_FSOP_DUPLICATE:
        ok = yamd_fileop_remove(app->fs_undo.to, err, sizeof err);
        if (ok && app->shell.file_selected_path[0] &&
            app_same_path(app->shell.file_selected_path, app->fs_undo.to))
            app_select_file(app, "");
        break;
    case YAMD_FSOP_RENAME:
        ok = yamd_fileop_move(app->fs_undo.to, app->fs_undo.from, err, sizeof err);
        if (ok) {
            app_rename_open_docs(app, app->fs_undo.to, app->fs_undo.from);
            (void)yamd_app_update_image_refs(app, app->fs_undo.to, app->fs_undo.from);
            app_select_file(app, app->fs_undo.from);
        }
        break;
    case YAMD_FSOP_TRASH:
        ok = yamd_fileop_move(app->fs_undo.to, app->fs_undo.from, err, sizeof err);
        if (ok) {
            (void)yamd_app_update_image_refs(app, app->fs_undo.to, app->fs_undo.from);
            app_select_file(app, app->fs_undo.from);
        }
        break;
    default:
        break;
    }
    if (!ok) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                 err[0] ? err : YAMD_T("nothing to undo"));
        return 0;
    }
    app->fs_undo.valid = 0;
    app_workspace_after_op(app);
    snprintf(app->message, sizeof app->message, "%s", YAMD_T("Undid last file operation"));
    return 1;
}

/* Waits for queued background recovery snapshots (NFR-PERF-034). Called by
 * app_free and exposed for tests and the crash fixture. Returns 1 when the
 * last write succeeded (or there was nothing to write). */
int yamd_app_flush_recovery_writes(yamd_app *app) {
    char err[256];
    int ok;
    if (!app || !app->recovery_writer) return 1;
    ok = yamd_recovery_writer_flush(app->recovery_writer);
    if (yamd_recovery_writer_take_error(app->recovery_writer, err, sizeof err))
        yamd_log_write(YAMD_LOG_WARN, "recovery snapshot: %s", err);
    return ok;
}

int yamd_app_flush_session_writes(yamd_app *app) {
    char err[256];
    int ok;
    if (!app || !app->session_writer) return 1;
    ok = yamd_session_writer_flush(app->session_writer);
    if (yamd_session_writer_take_error(app->session_writer, err, sizeof err))
        yamd_log_write(YAMD_LOG_WARN, "session write: %s", err);
    return ok;
}

/* Writes the session immediately (exit, or an explicit save). Any write still
 * queued on the writer thread is finished first so it cannot overwrite this
 * newer snapshot afterwards. An untitled-only session still records the
 * window and sidebar state in a zero-tab container; startup ignores the zero
 * tab list and still offers an untitled recovery draft. */
int yamd_app_save_session(yamd_app *app) {
    yamd_session sess;
    char err[256];
    int ok;

    if (!app) return 0;
    if (!app->session_path[0]) return 1;
    /* Session restore off means the session file is neither read nor written:
     * exiting must not overwrite a session saved earlier. */
    if (!app->settings.restore_session) return 1;
    if (app->session_writer) (void)yamd_session_writer_flush(app->session_writer);
    if (!app_session_build(app, &sess)) return 0;
    ok = yamd_session_write(app->session_path, &sess, err, sizeof err);
    if (!ok) yamd_log_write(YAMD_LOG_WARN, "session: %s", err);
    yamd_session_free(&sess);
    if (ok) app_session_mark_clean(app);
    return ok;
}

/* Window placement and sidebar state from a session. */
static void app_apply_session_layout(yamd_app *app, const yamd_session *sess) {
    if (sess->window.valid) {
        app->window.valid = 1;
        app->window.x = sess->window.x;
        app->window.y = sess->window.y;
        app->window.width = sess->window.width < 800 ? 800 : sess->window.width;
        app->window.height = sess->window.height < 600 ? 600 : sess->window.height;
        app->window.maximized = sess->window.maximized ? 1 : 0;
        app->window.has_position = sess->window.has_position ? 1 : 0;
    }
    app->sidebar.visible = sess->sidebar.visible ? 1 : 0;
    app->sidebar.ratio = sess->sidebar.ratio;
    app->sidebar.panel = sess->sidebar.panel;
    app->sidebar.outline_flat = sess->sidebar.outline_flat ? 1 : 0;
    app->shell.outline_flat = app->sidebar.outline_flat;
}

/* Opens the saved session's tabs, checking each path for a recovery snapshot
 * first, and restores the active tab and scroll offsets. Missing files are
 * skipped; a session whose tabs all disappeared leaves one untitled tab. */
static int app_restore_session(yamd_app *app, const yamd_session *sess) {
    char err[256];
    double now = yamd_clock_now();
    int i, out = 0, active_out = -1;

    if (!app || !sess || sess->tab_count <= 0) return 0;
    for (i = 0; i < app->tab_count && i < YAMD_APP_MAX_TABS; i++)
        yamd_doc_free(&app->tabs[i].doc);
    memset(app->tabs, 0, sizeof app->tabs);
    app->tab_count = 0;
    app->active_tab = 0;
    app->next_tab_id = 0;
    for (i = 0; i < sess->tab_count && out < YAMD_APP_MAX_TABS; i++) {
        const char *p = sess->tabs[i].path;
        yamd_doc tmp;
        yamd_recovery_snapshot snap;
        yamd_app_tab meta;
        int have = 0;

        if (!p || !p[0]) continue;
        memset(&meta, 0, sizeof meta);
        yamd_doc_init(&tmp);
        if (app->recovery_dir[0] && yamd_recovery_find(app->recovery_dir, p, &snap)) {
            if (app_snapshot_apply(&tmp, &snap)) {
                meta.recovered = 1;
                meta.snapshot_active = 1;
                meta.snapshot_armed = 1;
                meta.snapshot_next_at = now + 10.0;
                snprintf(meta.recovery_key, sizeof meta.recovery_key, "%s", p);
                have = 1;
            }
            yamd_recovery_snapshot_free(&snap);
        }
        if (have || yamd_file_open(&tmp, p, err, sizeof err)) {
            meta.doc = tmp;
            meta.id = ++app->next_tab_id;
            meta.view_scroll = sess->tabs[i].view_scroll;
            meta.editor_scroll = sess->tabs[i].editor_scroll;
            app->tabs[out] = meta;
            if (i == sess->active) active_out = out;
            out++;
        } else {
            yamd_doc_free(&tmp);
        }
    }
    if (out == 0) {
        yamd_app_tab *t = &app->tabs[0];
        memset(t, 0, sizeof *t);
        yamd_doc_init(&t->doc);
        t->id = ++app->next_tab_id;
        app->tab_count = 1;
        app->active_tab = 0;
        app->recovery_key[0] = '\0';
        app->snapshot_active = 0;
        app->snapshot_armed = 0;
        app->autosave_armed = 0;
        app->external_check_armed = 0;
        app->recovered = 0;
        app_apply_tab_scroll(app);
        yamd_app_title(app);
        return 1;
    }
    app->tab_count = out;
    if (active_out < 0) active_out = 0;
    if (active_out >= out) active_out = out - 1;
    {
        yamd_doc placeholder = app->doc; /* the empty document from init */
        app->doc = app->tabs[active_out].doc;
        app->tabs[active_out].doc = placeholder;
    }
    app->active_tab = active_out;
    app_slot_to_active(app);
    app_apply_tab_scroll(app);
    (void)app_append_untitled_recovery(app);
    if (app->recovered) {
        const char *base = app->doc.path ? yamd_file_base_name(app->doc.path) : YAMD_T("Untitled");
        snprintf(app->message, sizeof app->message, YAMD_T("Recovered unsaved changes for %.200s"), base);
    }
    yamd_app_title(app);
    return 1;
}

int yamd_app_start_mode(yamd_app *app, const char *path, yamd_start_mode mode) {
    char err[256];
    yamd_session sess;

    (void)yamd_app_load_fonts(app);
    /* Interface language (FR-PREF-003): built-in English and Simplified
     * Chinese plus any packs in <config dir>/lang/<id>.json. Packs load
     * before config.jsonc so the system-language default can pick a pack; an
     * unknown saved id falls back to the system language (English when no
     * installed language matches it). */
    yamd_i18n_init();
    if (app->settings_path[0]) (void)yamd_i18n_load_packs(app->settings_path);
    if (app->settings_path[0]) (void)yamd_settings_load(&app->settings, app->settings_path);
    (void)yamd_recent_files_deserialize(&app->recent, app->settings.recent_files_json);
    yamd_recent_files_set_save_history(&app->recent, app->settings.recent_save_history);
    if (!yamd_i18n_has_language(app->settings.ui_language)) {
        snprintf(app->settings.ui_language, sizeof app->settings.ui_language, "%s",
                 yamd_i18n_system_language());
    }
    (void)yamd_i18n_set_language(app->settings.ui_language);
    yamd_shell_set_export_menu(&app->shell, &app->settings.export_menu);
    /* Key bindings live in keybindings.jsonc beside config.jsonc; a missing or
     * malformed file leaves the built-in defaults in place (FR-CMD-002). */
    {
        yamd_keymap km;
        yamd_keymap_init(&km);
        if (app->settings_path[0]) {
            char kb_path[1120];
            if (yamd_keymap_path_from_config(app->settings_path, kb_path, sizeof kb_path))
                (void)yamd_keymap_load_file(&km, kb_path);
        }
        yamd_shell_set_keymap(&app->shell, &km);
    }
    app_apply_image_settings(app);
    app_apply_display_settings(app);
    app_spell_sync(app, 0);
    app_refresh_dirs(app);
    app->started = 1;
    if (mode == YAMD_START_WINDOW) {
        /* --new-window: an independent window opens the named file (when one
         * is given) or a fresh untitled document. It neither restores the
         * first window's session nor writes it on exit (FR-FILE-016). */
        app->session_path[0] = '\0';
        app->doc.file_readonly = 0;
        app->doc.readonly_user = 0;
        app->recovered = 0;
        if (path && path[0] && yamd_import_format_for_path(path) != YAMD_IMPORT_NONE) {
            if (!app_import_into_doc(&app->doc, path, err, sizeof err)) {
                snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
                yamd_log_write(YAMD_LOG_WARN, "%s", err);
                return 0;
            }
            snprintf(app->message, sizeof app->message, YAMD_T("Imported %s"),
                     yamd_file_base_name(path));
            yamd_app_title(app);
            return app_session_mark_clean(app);
        }
        if (path && path[0]) {
            if (yamd_file_open(&app->doc, path, err, sizeof err)) {
                yamd_app_title(app);
                return app_session_mark_clean(app);
            }
            if (yamd_doc_set_path(&app->doc, path)) {
                app->message[0] = '\0';
                app_apply_new_doc_eol(app, &app->doc);
                yamd_app_title(app);
                return app_session_mark_clean(app);
            }
            snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
            return 0;
        }
        app_apply_new_doc_eol(app, &app->doc);
        yamd_app_title(app);
        return app_session_mark_clean(app);
    }
    if (mode == YAMD_START_NEW) {
        /* --new: a fresh untitled document; the saved session and any recovery
         * draft are left alone. */
        app->doc.file_readonly = 0;
        app->doc.readonly_user = 0;
        app->recovered = 0;
        app_apply_new_doc_eol(app, &app->doc);
        yamd_app_title(app);
        return app_session_mark_clean(app);
    }
    if (!path) {
        if (app->settings.restore_session && app->session_path[0] &&
            yamd_session_read(app->session_path, &sess)) {
            int restored = 0;
            app_apply_session_layout(app, &sess);
            if (sess.tab_count > 0) restored = app_restore_session(app, &sess);
            yamd_session_free(&sess);
            if (restored) return app_session_mark_clean(app);
        }
        if (app_try_recover(app, NULL)) return app_session_mark_clean(app);
        app_apply_new_doc_eol(app, &app->doc);
        yamd_app_title(app);
        return app_session_mark_clean(app);
    }
    if (mode != YAMD_START_REOPEN && app_try_recover(app, path))
        return app_session_mark_clean(app);
    if (yamd_import_format_for_path(path) != YAMD_IMPORT_NONE) {
        if (!app_import_into_doc(&app->doc, path, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
            yamd_log_write(YAMD_LOG_WARN, "%s", err);
            return 0;
        }
        snprintf(app->message, sizeof app->message, YAMD_T("Imported %s"),
                 yamd_file_base_name(path));
        yamd_app_title(app);
        return app_session_mark_clean(app);
    }
    if (!yamd_file_open(&app->doc, path, err, sizeof err)) {
        /* A path that does not exist starts a new document there: docs/06
         * TC-FILE-015. The path is kept so that Save writes it. */
        if (yamd_doc_set_path(&app->doc, path)) {
            app->doc.file_readonly = 0;
            app->doc.readonly_user = 0;
            app->message[0] = '\0';
            app_apply_new_doc_eol(app, &app->doc);
            yamd_log_write(YAMD_LOG_WARN, "%s", err);
            yamd_app_title(app);
            return app_session_mark_clean(app);
        }
        snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
        return 0;
    }
    yamd_app_title(app);
    return app_session_mark_clean(app);
}

int yamd_app_start(yamd_app *app, const char *path) {
    return yamd_app_start_mode(app, path, YAMD_START_DEFAULT);
}

/* Window placement and sidebar state (docs/04 §4.4.8). A real window updates
 * the placement every frame from the backend; headless tests call the setter
 * directly. Both are part of the session signature, so a change schedules a
 * delayed write. */
int yamd_app_window_geometry(const yamd_app *app, yamd_window_geometry *out) {
    if (!app || !out) return 0;
    *out = app->window;
    return out->valid ? 1 : 0;
}

void yamd_app_set_window_geometry(yamd_app *app, const yamd_window_geometry *geom) {
    if (!app || !geom || !geom->valid) return;
    if (geom->width <= 0 || geom->height <= 0) return;
    app->window.valid = 1;
    app->window.x = geom->x;
    app->window.y = geom->y;
    app->window.width = geom->width < 800 ? 800 : geom->width;
    app->window.height = geom->height < 600 ? 600 : geom->height;
    app->window.maximized = geom->maximized ? 1 : 0;
    app->window.has_position = geom->has_position ? 1 : 0;
}

void yamd_app_set_sidebar(yamd_app *app, int visible, float ratio, int panel) {
    if (!app) return;
    if (!(ratio > 0.0f) || !isfinite(ratio)) ratio = 0.25f;
    if (ratio < 0.05f) ratio = 0.05f;
    if (ratio > 0.8f) ratio = 0.8f;
    if (panel < 0 || panel > YAMD_SIDEBAR_BACKLINKS) panel = YAMD_SIDEBAR_OUTLINE;
    app->sidebar.visible = visible ? 1 : 0;
    app->sidebar.ratio = ratio;
    app->sidebar.panel = panel;
}

const yamd_sidebar_state *yamd_app_sidebar(const yamd_app *app) {
    return app ? &app->sidebar : NULL;
}

const char *yamd_app_title(yamd_app *app) {
    const char *base = app->doc.path ? yamd_file_base_name(app->doc.path) : YAMD_T("Untitled");
    snprintf(app->title, sizeof app->title, "%s%s%s - YaMD", base,
             app->recovered ? YAMD_T(" (Recovered)") : "", app->doc.modified ? " *" : "");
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
static char *range_copy_bytes(const yamd_doc *doc, size_t a, size_t b, size_t *out_len) {
    const char *src;
    char *buf;
    size_t n;
    if (!doc || !out_len) return NULL;
    n = doc->len;
    if (a > b || b > n) return NULL;
    src = yamd_doc_text(doc);
    if (!src && b > a) return NULL;
    buf = (char *)malloc((b - a) + 1);
    if (!buf) return NULL;
    if (b > a) memcpy(buf, src + a, b - a);
    buf[b - a] = '\0';
    *out_len = b - a;
    return buf;
}

static void line_bounds_for_clip(const yamd_doc *doc, size_t *out_s, size_t *out_e) {
    const char *src = yamd_doc_text(doc);
    size_t len = doc->len, p = doc->caret, s0, e0;
    if (p > len) p = len;
    s0 = p;
    while (s0 > 0 && src[s0 - 1] != '\n') s0--;
    e0 = p;
    while (e0 < len && src[e0] != '\n') e0++;
    if (e0 < len) e0++;
    *out_s = s0;
    *out_e = e0;
}

/* ---- FR-WYS-024 multi-cursor routing helpers (plan D7) ---- */

/* Folds an active multi-cursor set to its primary cursor (doc->caret/anchor)
 * in place. Never allocates; a set that is already single is left alone. */
static void collapse_cursors_to_main(yamd_doc *doc) {
    if (doc->cursors.count > 1)
        (void)yamd_caret_set_clear_to_single(&doc->cursors, doc->anchor, doc->caret);
}

static const char *doc_eol_str(const yamd_doc *doc, size_t *out_len) {
    switch (doc->eol) {
    case YAMD_EOL_CRLF: *out_len = 2; return "\r\n";
    case YAMD_EOL_CR: *out_len = 1; return "\r";
    default: *out_len = 1; return "\n";
    }
}

/* Primary caret follows the shell's view: mark it for reveal after a
 * multi-cursor move/insert. */
static void app_mc_reveal(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    if (sh->render) {
        sh->view.goal_valid = 0;
        yamd_doc_view_reveal(&sh->view);
    } else {
        sh->editor.goal_valid = 0;
        yamd_editor_reveal(&sh->editor);
    }
}

/* Multi-cursor text insertion: the same committed text at every cursor
 * (typing, IME commit, Enter). Atomic - on failure nothing changes. */
static int app_mc_insert_text(yamd_app *app, const char *utf8, size_t len) {
    const yamd_caret_set *cs = yamd_doc_cursors(&app->doc);
    yamd_caret_set in;
    const char **texts;
    size_t *lens;
    size_t i;
    int ok = 0;

    if (cs->count <= 1) return 0;
    yamd_caret_set_init(&in);
    if (!yamd_caret_set_clone(&in, cs)) return 0;
    texts = (const char **)calloc(in.count, sizeof *texts);
    lens = (size_t *)calloc(in.count, sizeof *lens);
    if (texts && lens) {
        for (i = 0; i < in.count; i++) {
            texts[i] = utf8 ? utf8 : "";
            lens[i] = len;
        }
        ok = yamd_doc_replace_many(&app->doc, &in, texts, lens);
    }
    free(texts);
    free(lens);
    yamd_caret_set_free(&in);
    if (ok) {
        app->doc.pending_bold = 0;
        yamd_app_title(app);
        app_mc_reveal(app);
    }
    return ok;
}

/* Multi-cursor Backspace/Delete: each cursor with a selection deletes it; each
 * point cursor deletes one grapheme before (Backspace) or after (Delete) it.
 * A point cursor with nothing to delete stays where it is; if that position
 * collides with another cursor's deletion range it is dropped and the batch
 * is retried without it (the deletion cursor maps onto the same spot anyway).
 * Offsets at 0 (Backspace) and len (Delete) are simply skipped. */
static int app_mc_delete(yamd_app *app, int backspace) {
    yamd_doc *doc = &app->doc;
    const yamd_caret_set *cs = yamd_doc_cursors(doc);
    const char *text = yamd_doc_text(doc);
    size_t len = doc->len, i;
    yamd_caret_set *work = NULL;
    size_t work_count = 0, skipped = 0;
    const char **texts = NULL;
    size_t *lens = NULL;
    int ok = 0;

    if (cs->count <= 1) return 0;
    work = (yamd_caret_set *)calloc(1, sizeof *work);
    if (!work) return 0;
    yamd_caret_set_init(work);
    if (!yamd_caret_set_reserve(work, cs->count)) {
        free(work);
        return 0;
    }
    for (i = 0; i < cs->count; i++) {
        size_t a = cs->items[i].anchor, c = cs->items[i].caret;
        size_t lo = a < c ? a : c, hi = a < c ? c : a;
        size_t nlo = lo, nhi = hi;
        if (lo == hi) {
            if (backspace) {
                nlo = yamd_grapheme_prev(text, len, lo);
            } else {
                nhi = yamd_grapheme_next(text, len, hi);
            }
        }
        work->items[i].anchor = nlo;
        work->items[i].caret = nhi;
    }
    work->count = cs->count;
    texts = (const char **)calloc(cs->count, sizeof *texts);
    lens = (size_t *)calloc(cs->count, sizeof *lens);
    if (!texts || !lens) goto done;

    for (i = 0; i < work->count; i++) texts[i] = "";
    if (yamd_doc_replace_many(doc, work, texts, lens)) {
        ok = 1;
        goto done;
    }
    /* Retry without the no-op cursors that collided with a deletion range. */
    {
        size_t w = 0;
        for (i = 0; i < work->count; i++) {
            size_t lo = work->items[i].anchor, hi = work->items[i].caret;
            if (lo == hi) {
                skipped = 1;
                continue;
            }
            work->items[w++] = work->items[i];
        }
        work_count = w;
        if (skipped && work_count > 0) {
            work->count = work_count;
            ok = yamd_doc_replace_many(doc, work, texts, lens);
        } else if (skipped && work_count == 0) {
            /* Nothing to delete at all: keep the cursor set as it is. */
            ok = 1;
        }
    }
done:
    free(texts);
    free(lens);
    yamd_caret_set_free(work);
    free(work);
    if (ok) {
        yamd_app_title(app);
        app_mc_reveal(app);
    }
    return ok;
}

/* Multi-cursor caret movement: Left/Right by grapheme, Up/Down by line
 * keeping the logical column (clamped to the target line's content end),
 * Home/End to the line's ends. Shift extends each cursor's anchor, otherwise
 * selections collapse (Left/Right to the selection edge) and move as points.
 * Results are normalised with the primary cursor of the moving end kept. */
static int app_mc_move(yamd_app *app, int key, int extend) {
    yamd_doc *doc = &app->doc;
    yamd_caret_set *cs = &doc->cursors;
    const char *text = yamd_doc_text(doc);
    size_t len = doc->len, i;
    int line_count = yamd_doc_line_count(doc);

    if (cs->count <= 1) return 0;
    if (line_count < 1) line_count = 1;
    for (i = 0; i < cs->count; i++) {
        size_t a = cs->items[i].anchor, c = cs->items[i].caret;
        size_t lo = a < c ? a : c, hi = a < c ? c : a;
        size_t na = a, nc = c;
        int line = 1, col = 1;
        switch (key) {
        case YAMD_UI_KEY_LEFT:
            if (!extend && lo != hi) {
                na = nc = lo;
                break;
            }
            nc = yamd_grapheme_prev(text, len, c);
            if (!extend) na = nc;
            break;
        case YAMD_UI_KEY_RIGHT:
            if (!extend && lo != hi) {
                na = nc = hi;
                break;
            }
            nc = yamd_grapheme_next(text, len, c);
            if (!extend) na = nc;
            break;
        case YAMD_UI_KEY_UP:
        case YAMD_UI_KEY_DOWN: {
            int dir = key == YAMD_UI_KEY_UP ? -1 : 1;
            yamd_doc_line_col(doc, c, &line, &col);
            if (line < 1) line = 1;
            if (line > line_count) line = line_count;
            if (line + dir >= 1 && line + dir <= line_count) {
                size_t to = yamd_editor_column_offset(doc, line + dir, col);
                nc = to;
                if (!extend) na = to;
            } else if (!extend) {
                na = nc = c;
            }
            break;
        }
        case YAMD_UI_KEY_HOME:
        case YAMD_UI_KEY_END: {
            size_t st, en;
            yamd_doc_line_col(doc, c, &line, &col);
            if (line < 1) line = 1;
            if (line > line_count) line = line_count;
            st = yamd_doc_line_start(doc, line);
            if (key == YAMD_UI_KEY_HOME) {
                nc = st;
            } else {
                en = line + 1 <= line_count ? yamd_doc_line_start(doc, line + 1) : len;
                if (en > st && text[en - 1] == '\n') en--;
                if (en > st && text[en - 1] == '\r') en--;
                nc = en;
            }
            if (!extend) na = nc;
            break;
        }
        default:
            return 0;
        }
        cs->items[i].anchor = na;
        cs->items[i].caret = nc;
    }
    if (!yamd_caret_set_normalize(cs, text, len, 1)) return 0;
    doc->anchor = cs->items[0].anchor;
    doc->caret = cs->items[0].caret;
    app_mc_reveal(app);
    return 1;
}

/* Inserts already-EOL-normalised pasted text: with several cursors the plan
 * decides per-line distribution vs broadcast (FR-WYS-024, plan D7); with one
 * cursor it is the existing yamd_doc_insert. Shows the failure message on
 * error and returns 1 on success. */
static int app_paste_text(yamd_app *app, const char *text, size_t len) {
    const yamd_caret_set *cs = yamd_doc_cursors(&app->doc);
    if (cs->count > 1) {
        yamd_mc_paste_plan plan;
        yamd_caret_set in;
        const char **texts = NULL;
        size_t *lens = NULL;
        size_t eol_len = 1, i;
        const char *eol = doc_eol_str(&app->doc, &eol_len);
        int ok = 0;

        yamd_caret_set_init(&in);
        if (!yamd_caret_set_clone(&in, cs)) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
            return 0;
        }
        if (!yamd_multicaret_paste_plan(text, len, eol, eol_len, in.count, &plan)) {
            yamd_caret_set_free(&in);
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
            return 0;
        }
        texts = (const char **)calloc(in.count, sizeof *texts);
        lens = (size_t *)calloc(in.count, sizeof *lens);
        if (texts && lens) {
            for (i = 0; i < in.count; i++) {
                if (plan.mode == YAMD_MC_PASTE_PER_LINE) {
                    texts[i] = plan.lines[i].ptr;
                    lens[i] = plan.lines[i].len;
                } else {
                    texts[i] = text;
                    lens[i] = len;
                }
            }
            ok = yamd_doc_replace_many(&app->doc, &in, texts, lens);
        }
        free(texts);
        free(lens);
        yamd_mc_paste_plan_free(&plan);
        yamd_caret_set_free(&in);
        if (!ok) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("the paste could not be applied"));
            return 0;
        }
        app_mc_reveal(app);
        return 1;
    }
    if (!yamd_doc_insert(&app->doc, text, len)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("the paste could not be applied"));
        return 0;
    }
    return 1;
}

static int clipboard_take(yamd_app *app, int cut) {
    size_t len = 0, a = 0, b = 0;
    int whole = !yamd_doc_has_selection(&app->doc);
    char *buf, *html = NULL, *rtf = NULL;
    size_t html_len = 0;
    /* FR-WYS-024 (plan D7): with several cursors, Copy joins every non-empty
     * selection in document order with the document's EOL; Cut additionally
     * deletes them in one batch (empty cursors travel along as zero-length
     * replacements so the batch shift maps them). No non-empty selection at
     * all keeps the single-cursor whole-line behaviour below. */
    if (yamd_doc_cursors(&app->doc)->count > 1) {
        const yamd_caret_set *cs = yamd_doc_cursors(&app->doc);
        struct mc_clip_span {
            size_t lo, hi;
        } *spans = (struct mc_clip_span *)malloc(cs->count * sizeof *spans);
        size_t n = 0, i, j, total = 0, eol_len = 1;
        const char *eol = doc_eol_str(&app->doc, &eol_len);
        char *join = NULL;
        if (!spans) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
            return 0;
        }
        for (i = 0; i < cs->count; i++) {
            size_t ca = cs->items[i].anchor, cc = cs->items[i].caret;
            size_t clo = ca < cc ? ca : cc, chi = ca < cc ? cc : ca;
            if (clo < chi) {
                spans[n].lo = clo;
                spans[n].hi = chi;
                n++;
            }
        }
        if (n > 0) {
            const char *text = yamd_doc_text(&app->doc);
            for (i = 1; i < n; i++) {
                struct mc_clip_span key = spans[i];
                j = i;
                while (j > 0 && key.lo < spans[j - 1].lo) {
                    spans[j] = spans[j - 1];
                    j--;
                }
                spans[j] = key;
            }
            for (i = 0; i < n; i++) total += spans[i].hi - spans[i].lo + (i + 1 < n ? eol_len : 0);
            join = (char *)malloc(total + 1);
            if (!join) {
                free(spans);
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
                return 0;
            }
            {
                size_t at = 0;
                for (i = 0; i < n; i++) {
                    memcpy(join + at, text + spans[i].lo, spans[i].hi - spans[i].lo);
                    at += spans[i].hi - spans[i].lo;
                    if (i + 1 < n) {
                        memcpy(join + at, eol, eol_len);
                        at += eol_len;
                    }
                }
                join[at] = '\0';
            }
            if (!app->ui) {
                free(join);
                free(spans);
                snprintf(app->message, sizeof app->message, "%s",
                         YAMD_T("no window to reach the clipboard through"));
                return 0;
            }
            yamd_ui_clipboard_set(app->ui, join);
            free(join);
            if (cut && !yamd_doc_readonly(&app->doc)) {
                yamd_caret_set in;
                const char **texts = NULL;
                size_t *lens = NULL;
                int ok = 0;
                yamd_caret_set_init(&in);
                if (yamd_caret_set_clone(&in, cs)) {
                    texts = (const char **)calloc(in.count, sizeof *texts);
                    lens = (size_t *)calloc(in.count, sizeof *lens);
                    if (texts && lens) {
                        for (i = 0; i < in.count; i++) texts[i] = "";
                        ok = yamd_doc_replace_many(&app->doc, &in, texts, lens);
                    }
                }
                free(texts);
                free(lens);
                yamd_caret_set_free(&in);
                free(spans);
                if (!ok) {
                    snprintf(app->message, sizeof app->message, "%s",
                             YAMD_T("the edit could not be applied"));
                    return 0;
                }
                app_mc_reveal(app);
                yamd_app_title(app);
                return 1;
            }
            free(spans);
            return 1;
        }
        free(spans);
        /* fall through: nothing selected, keep the single-cursor behaviour */
    }
    if (whole) line_bounds_for_clip(&app->doc, &a, &b);
    else if (!yamd_doc_selection(&app->doc, &a, &b)) return 1;
    buf = range_copy_bytes(&app->doc, a, b, &len);
    if (!buf) return 1;
    if (!app->ui) {
        free(buf);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("no window to reach the clipboard through"));
        return 0;
    }
    /* FR-CLIP-001: plain text, HTML fragment and RTF in one clipboard put. */
    if (yamd_clipboard_markdown_to_html(buf, len, &html, &html_len, &rtf) && html) {
        yamd_ui_clipboard_set_html_rtf(app->ui, buf, html, rtf);
    } else {
        yamd_ui_clipboard_set(app->ui, buf);
    }
    free(html);
    free(rtf);
    free(buf);
    if (cut) {
        int ok;
        if (whole) {
            ok = yamd_doc_replace(&app->doc, a, b, "", 0);
            if (ok) {
                size_t now = app->doc.len;
                app->doc.caret = app->doc.anchor = a <= now ? a : now;
            }
        } else {
            ok = yamd_doc_backspace(&app->doc);
        }
        if (!ok) return 0;
        yamd_app_title(app);
    }
    return 1;
}

/* FR-CLIP-002: 0 Markdown source, 1 HTML code text, 2 unstyled HTML+plain, 3 plain only. */
static int clipboard_copy_as(yamd_app *app, int kind) {
    size_t len = 0, a = 0, b = 0;
    char *buf;
    if (!yamd_doc_has_selection(&app->doc)) line_bounds_for_clip(&app->doc, &a, &b);
    else if (!yamd_doc_selection(&app->doc, &a, &b)) return 1;
    buf = range_copy_bytes(&app->doc, a, b, &len);
    if (!buf) return 1;
    if (!app->ui) {
        free(buf);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("no window to reach the clipboard through"));
        return 0;
    }
    if (kind == 1 || kind == 2) {
        char *html = NULL, *rtf = NULL;
        size_t html_len = 0;
        if (yamd_clipboard_markdown_to_html(buf, len, &html, &html_len, &rtf) && html) {
            if (kind == 1) yamd_ui_clipboard_set(app->ui, html);
            else yamd_ui_clipboard_set_html_rtf(app->ui, buf, html, rtf);
        } else {
            yamd_ui_clipboard_set(app->ui, buf);
        }
        free(html);
        free(rtf);
    } else {
        yamd_ui_clipboard_set(app->ui, buf);
    }
    free(buf);
    return 1;
}

/* ---- image insertion, upload and reference updates (FR-IMG-001/002/005/007/008) ---- */

/* Built-in 1x1 PNG uploaded by "Test upload" (FR-IMG-008): a real, decodable
 * image so a tool that works at all will accept it. */
static const unsigned char kUploadTestPng[] = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
    0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00,
    0x0D, 0x49, 0x44, 0x41, 0x54, 0x78, 0xDA, 0x63, 0x64, 0x60, 0xF8, 0x5F,
    0x0F, 0x00, 0x02, 0x87, 0x01, 0x80, 0xEB, 0x47, 0xBA, 0x92, 0x00, 0x00,
    0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};

static int app_default_upload_run(void *user, const char *command, const char *path, char *out,
                                  size_t out_cap, char *err, size_t err_cap) {
    return yamd_process_capture_ex(command, path, out, out_cap, err, err_cap, 30000,
                                   app_upload_cancel_check, user);
}

static void app_trim_upload_out(char *s) {
    char *p = s, *q, *http;
    size_t n;
    if (!s) return;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    /* A tool may log a banner before the address ("[PicGo SUCCESS] https://...").
     * When the output contains an http(s) URL, keep that address; otherwise
     * keep the first trimmed line (a custom uploader may return any handle). */
    http = strstr(s, "https://");
    q = strstr(s, "http://");
    if (q && (!http || q < http)) http = q;
    if (http) {
        char *end = http;
        while (*end && *end != ' ' && *end != '\t' && *end != '\r' && *end != '\n' &&
               *end != '"' && *end != '\'' && *end != '<' && *end != '>')
            end++;
        n = (size_t)(end - http);
        while (n > 0 && (http[n - 1] == '.' || http[n - 1] == ',' || http[n - 1] == ';'))
            n--;
        memmove(s, http, n);
        s[n] = '\0';
        return;
    }
    for (q = s; *q; q++) {
        if (*q == '\r' || *q == '\n') {
            *q = '\0';
            break;
        }
    }
    q = s + strlen(s);
    while (q > s && (q[-1] == ' ' || q[-1] == '\t')) *--q = '\0';
}

/* Saves an upload-tool preset and command (FR-IMG-008). For command-driven
 * presets the command is trimmed; an empty one is allowed for Save
 * (effectively disabling upload) but rejected for Test upload. The built-in
 * iPic URL-scheme preset has no command (the bridge supplies it). A changed
 * command drops the one-time command line confirmation (NFR-SEC-003) so the
 * new command line is shown before it runs. */
static int app_upload_settings_store(yamd_app *app, int preset, const char *command,
                                     int require_command, int save) {
    char cmd[1024];
    const char *s = command ? command : "";
    const char *p;
    size_t start = 0, len, n;
    if (preset < 0 || preset >= YAMD_UPLOAD_PRESET_COUNT) preset = YAMD_UPLOAD_PRESET_CUSTOM;
    if (preset == YAMD_UPLOAD_PRESET_IPIC) {
        cmd[0] = '\0';
    } else {
        while (s[start] == ' ' || s[start] == '\t') start++;
        for (p = s; *p; p++) {
            if (*p == '\r' || *p == '\n') {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid upload command"));
                return 0;
            }
        }
        len = strlen(s);
        while (len > start && (s[len - 1] == ' ' || s[len - 1] == '\t')) len--;
        n = len - start;
        if (n + 1 > sizeof cmd) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("the upload command is too long"));
            return 0;
        }
        memcpy(cmd, s + start, n);
        cmd[n] = '\0';
        if (require_command && n == 0) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("No upload command configured"));
            return 0;
        }
    }
    if (strcmp(cmd, app->settings.image_upload_command) != 0)
        app->settings.image_upload_confirmed = 0;
    app->settings.image_upload_preset = preset;
    snprintf(app->settings.image_upload_command, sizeof app->settings.image_upload_command, "%s",
             cmd);
    if (save && app->settings_path[0] &&
        !yamd_settings_save(&app->settings, app->settings_path)) {
        snprintf(app->message, sizeof app->message, YAMD_T("cannot write %.230s"), app->settings_path);
        return 0;
    }
    return 1;
}

/* Applies the Preferences dialog (FR-PREF-001, FR-IMG-002/008): reads every
 * page's working fields from the shell, validates them, writes the candidate
 * settings to config.jsonc and only then commits them to the app and the live
 * window (theme, font size, status bar, code highlighting, strict mode,
 * remote images, autosave timer). A failed save leaves the old settings in
 * place. */
static int app_preferences_apply(yamd_app *app) {
    yamd_shell *sh;
    yamd_settings next;
    char folder[1024], cmd[1024], ext_cmd[1024], code_lang[64], light_theme[64], dark_theme[64];
    char font_family[YAMD_FONT_FAMILY_MAX];
    char export_dir[1024], ui_lang[YAMD_UI_LANGUAGE_MAX];
    char spell_dict[1024];
    yamd_export_menu cleaned_menu;
    const char *f, *c, *p;
    size_t start, len, n;
    int rule, preset, font_size, content_width, eol, autosave, i, fi;
    int autosave_changed;

    if (!app) return 0;
    sh = &app->shell;
    /* On the Image page in document scope the active fields hold the
     * document's overrides; the global Image values live in the global copy
     * the scope switch kept. Other pages always write global settings. */
    if (sh->preferences_scope == 1) {
        rule = sh->preferences_global_rule;
        f = sh->preferences_global_folder;
    } else {
        rule = sh->preferences_rule;
        f = sh->preferences_folder;
    }
    if (rule < YAMD_IMAGE_KEEP || rule > YAMD_IMAGE_UPLOAD) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid image save rule"));
        return 0;
    }
    start = 0;
    while (f[start] == ' ' || f[start] == '\t') start++;
    for (p = f; *p; p++) {
        if (*p == '\r' || *p == '\n') {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid image folder"));
            return 0;
        }
    }
    len = strlen(f);
    while (len > start && (f[len - 1] == ' ' || f[len - 1] == '\t')) len--;
    n = len - start;
    if (n + 1 > sizeof folder) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("The image folder path is too long"));
        return 0;
    }
    memcpy(folder, f + start, n);
    folder[n] = '\0';

    preset = sh->preferences_upload_preset;
    if (preset < 0 || preset >= YAMD_UPLOAD_PRESET_COUNT) preset = YAMD_UPLOAD_PRESET_CUSTOM;
    c = sh->preferences_upload_command;
    if (preset == YAMD_UPLOAD_PRESET_IPIC) {
        cmd[0] = '\0';
    } else {
        start = 0;
        while (c[start] == ' ' || c[start] == '\t') start++;
        for (p = c; *p; p++) {
            if (*p == '\r' || *p == '\n') {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid upload command"));
                return 0;
            }
        }
        len = strlen(c);
        while (len > start && (c[len - 1] == ' ' || c[len - 1] == '\t')) len--;
        n = len - start;
        if (n + 1 > sizeof cmd) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("the upload command is too long"));
            return 0;
        }
        memcpy(cmd, c + start, n);
        cmd[n] = '\0';
    }

    /* External command template (FR-IO-007): trimmed single line, may be
     * empty to disable the feature. Control line breaks are rejected. */
    {
        const char *ec = sh->preferences_export_command;
        size_t es = 0, elen;
        while (ec[es] == ' ' || ec[es] == '\t') es++;
        for (p = ec; *p; p++) {
            if (*p == '\r' || *p == '\n') {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid external command"));
                return 0;
            }
        }
        elen = strlen(ec);
        while (elen > es && (ec[elen - 1] == ' ' || ec[elen - 1] == '\t')) elen--;
        if (elen - es + 1 > sizeof ext_cmd) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("the external command is too long"));
            return 0;
        }
        memcpy(ext_cmd, ec + es, elen - es);
        ext_cmd[elen - es] = '\0';
    }

    font_size = (int)(sh->preferences_font_size + 0.5);
    if (!(sh->preferences_font_size >= (double)YAMD_FONT_SIZE_MIN - 0.001 &&
          sh->preferences_font_size <= (double)YAMD_FONT_SIZE_MAX + 0.001) ||
        font_size < YAMD_FONT_SIZE_MIN || font_size > YAMD_FONT_SIZE_MAX) {
        snprintf(app->message, sizeof app->message, YAMD_T("Font size must be between %d and %d"),
                 YAMD_FONT_SIZE_MIN, YAMD_FONT_SIZE_MAX);
        return 0;
    }
    content_width = (int)(sh->preferences_content_width + 0.5);
    if (!(sh->preferences_content_width >= (double)YAMD_CONTENT_WIDTH_MIN - 0.001 &&
          sh->preferences_content_width <= (double)YAMD_CONTENT_WIDTH_MAX + 0.001) ||
        content_width < YAMD_CONTENT_WIDTH_MIN || content_width > YAMD_CONTENT_WIDTH_MAX) {
        snprintf(app->message, sizeof app->message,
                 YAMD_T("Content width must be between %d and %d"),
                 YAMD_CONTENT_WIDTH_MIN, YAMD_CONTENT_WIDTH_MAX);
        return 0;
    }
    if (!yamd_settings_clean_language(sh->preferences_font_family, font_family,
                                      sizeof font_family)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid font"));
        return 0;
    }
    if (font_family[0]) {
        int choice = yamd_font_choice_index(font_family);
        if (choice <= 0 || !yamd_font_choice_available(choice)) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid font"));
            return 0;
        }
    }
    eol = sh->preferences_default_eol;
    if (eol < YAMD_DEFAULT_EOL_LF || eol > YAMD_DEFAULT_EOL_CR) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid default line ending"));
        return 0;
    }
    if (!yamd_settings_clean_ui_language(sh->preferences_language, ui_lang, sizeof ui_lang)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid interface language"));
        return 0;
    }
    if (!yamd_i18n_has_language(ui_lang)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Unknown interface language"));
        return 0;
    }
    if (!yamd_settings_clean_language(sh->preferences_code_default_language, code_lang,
                                      sizeof code_lang)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid default code language"));
        return 0;
    }
    if (!yamd_settings_clean_theme_name(sh->preferences_light_theme, light_theme,
                                        sizeof light_theme)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid light theme name"));
        return 0;
    }
    if (!yamd_settings_clean_theme_name(sh->preferences_dark_theme, dark_theme,
                                        sizeof dark_theme)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid dark theme name"));
        return 0;
    }
    {
        const char *ed = sh->preferences_export_dir;
        size_t es = 0, elen;
        while (ed[es] == ' ' || ed[es] == '\t') es++;
        for (p = ed; *p; p++) {
            if (*p == '\r' || *p == '\n') {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid export folder"));
                return 0;
            }
        }
        elen = strlen(ed);
        while (elen > es && (ed[elen - 1] == ' ' || ed[elen - 1] == '\t')) elen--;
        if (elen - es + 1 > sizeof export_dir) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("The export folder path is too long"));
            return 0;
        }
        memcpy(export_dir, ed + es, elen - es);
        export_dir[elen - es] = '\0';
        /* Expand now so a relative folder works in this session, not only
         * after the next load of config.jsonc. */
        if (export_dir[0] && app->settings_path[0]) {
            char resolved[1024];
            if (!yamd_settings_resolve_export_dir(export_dir, app->settings_path, resolved,
                                                  sizeof resolved)) {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid export folder"));
                return 0;
            }
            snprintf(export_dir, sizeof export_dir, "%s", resolved);
        }
    }
    cleaned_menu = sh->preferences_export_menu;
    yamd_export_menu_normalize(&cleaned_menu);
    for (fi = 0; fi < YAMD_EXPORT_FORMAT_COUNT; fi++) {
        char clean[YAMD_EXPORT_MENU_LABEL_MAX + 1];
        if (!yamd_export_menu_clean_label(cleaned_menu.label[fi], clean, sizeof clean)) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid export menu label"));
            return 0;
        }
        snprintf(cleaned_menu.label[fi], sizeof cleaned_menu.label[fi], "%s", clean);
    }
    autosave = (int)(sh->preferences_autosave_interval + 0.5);
    if (!(sh->preferences_autosave_interval >= -0.001 &&
          sh->preferences_autosave_interval <= (double)YAMD_AUTOSAVE_MAX + 0.001) ||
        autosave < 0 || autosave > YAMD_AUTOSAVE_MAX) {
        snprintf(app->message, sizeof app->message,
                 YAMD_T("Autosave interval must be between 0 and %d seconds"), YAMD_AUTOSAVE_MAX);
        return 0;
    }

    /* Spelling page: an enabled checker needs a readable Hunspell .dic. */
    {
        const char *sd = sh->preferences_spell_dictionary;
        size_t ss = 0, slen;
        while (sd[ss] == ' ' || sd[ss] == '\t') ss++;
        for (p = sd; *p; p++) {
            if (*p == '\r' || *p == '\n') {
                snprintf(app->message, sizeof app->message, "%s",
                         YAMD_T("Invalid spelling dictionary path"));
                return 0;
            }
        }
        slen = strlen(sd);
        while (slen > ss && (sd[slen - 1] == ' ' || sd[slen - 1] == '\t')) slen--;
        if (slen - ss + 1 > sizeof spell_dict) {
            snprintf(app->message, sizeof app->message, "%s",
                     YAMD_T("The spelling dictionary path is too long"));
            return 0;
        }
        memcpy(spell_dict, sd + ss, slen - ss);
        spell_dict[slen - ss] = '\0';
        if (sh->preferences_spell_check && !spell_dict[0]) {
            snprintf(app->message, sizeof app->message, "%s",
                     YAMD_T("Choose a spelling dictionary in Preferences"));
            return 0;
        }
        if (sh->preferences_spell_check && spell_dict[0] && !yamd_path_exists(spell_dict)) {
            snprintf(app->message, sizeof app->message, "%s",
                     YAMD_T("Dictionary not found"));
            return 0;
        }
    }

    next = app->settings;
    next.remote_images = sh->preferences_remote_images ? 1 : 0;
    next.image_insert_rule = rule;
    snprintf(next.image_folder, sizeof next.image_folder, "%s", folder);
    next.image_path_relative = sh->preferences_scope == 1
                                   ? (sh->preferences_global_relative ? 1 : 0)
                                   : (sh->preferences_relative ? 1 : 0);
    next.image_path_dot_prefix = sh->preferences_scope == 1
                                     ? (sh->preferences_global_dot_prefix ? 1 : 0)
                                     : (sh->preferences_dot_prefix ? 1 : 0);
    if (strcmp(cmd, next.image_upload_command) != 0) next.image_upload_confirmed = 0;
    next.image_upload_preset = preset;
    snprintf(next.image_upload_command, sizeof next.image_upload_command, "%s", cmd);
    next.restore_session = sh->preferences_restore_session ? 1 : 0;
    next.auto_update = sh->preferences_auto_update ? 1 : 0;
    snprintf(next.ui_language, sizeof next.ui_language, "%s", ui_lang);
    next.dark_mode = sh->preferences_dark ? 1 : 0;
    snprintf(next.light_theme, sizeof next.light_theme, "%s", light_theme);
    snprintf(next.dark_theme, sizeof next.dark_theme, "%s", dark_theme);
    next.font_size = font_size;
    next.content_width = content_width;
    snprintf(next.font_family, sizeof next.font_family, "%s", font_family);
    next.show_status_bar = sh->preferences_show_status_bar ? 1 : 0;
    next.default_eol = eol;
    next.auto_pair_brackets = sh->preferences_auto_pair_brackets ? 1 : 0;
    next.auto_pair_markdown = sh->preferences_auto_pair_markdown ? 1 : 0;
    next.smart_quotes = sh->preferences_smart_quotes ? 1 : 0;
    next.smart_dashes = sh->preferences_smart_dashes ? 1 : 0;
    next.code_highlight = sh->preferences_code_highlight ? 1 : 0;
    next.markdown_strict = sh->preferences_markdown_strict ? 1 : 0;
    next.code_line_numbers = sh->preferences_code_line_numbers ? 1 : 0;
    next.code_wrap = sh->preferences_code_wrap ? 1 : 0;
    next.spell_check = sh->preferences_spell_check ? 1 : 0;
    snprintf(next.spell_dictionary, sizeof next.spell_dictionary, "%s", spell_dict);
    snprintf(next.code_default_language, sizeof next.code_default_language, "%s", code_lang);
    snprintf(next.export_dir, sizeof next.export_dir, "%s", export_dir);
    if (strcmp(ext_cmd, next.export_command) != 0) next.export_command_confirmed = 0;
    snprintf(next.export_command, sizeof next.export_command, "%s", ext_cmd);
    next.export_menu = cleaned_menu;
    next.auto_save_interval = autosave;

    if (app->settings_path[0] && !yamd_settings_save(&next, app->settings_path)) {
        snprintf(app->message, sizeof app->message, YAMD_T("cannot write %.230s"), app->settings_path);
        return 0;
    }
    if (app->settings_path[0]) {
        char kb_path[1120];
        if (yamd_keymap_path_from_config(app->settings_path, kb_path, sizeof kb_path) &&
            !yamd_keymap_save_file(&sh->preferences_keymap, kb_path)) {
            snprintf(app->message, sizeof app->message, YAMD_T("cannot write %.230s"), kb_path);
            return 0;
        }
    }
    yamd_shell_set_keymap(sh, &sh->preferences_keymap);
    autosave_changed = next.auto_save_interval != app->settings.auto_save_interval;
    if (next.auto_update && !app->settings.auto_update) app->update_auto_checked = 0;
    app->settings = next;
    (void)yamd_i18n_set_language(app->settings.ui_language);
    yamd_app_title(app);
    yamd_shell_set_export_menu(sh, &app->settings.export_menu);
    yamd_doc_view_set_remote_images(&app->shell.view, yamd_app_remote_images_active(app));
    app_apply_display_settings(app);
    app_spell_sync(app, 1);
    if (app->settings.spell_check && !app->spell_loaded) return 0;
    if (autosave_changed) {
        /* A new interval takes effect now rather than after the old timer. */
        app->autosave_armed = 0;
        for (i = 0; i < app->tab_count; i++) app->tabs[i].autosave_armed = 0;
    }
    snprintf(app->message, sizeof app->message, "%s", YAMD_T("Preferences saved"));
    return 1;
}

/* Saves the Image page's document scope into the active document's front
 * matter (FR-IMG-002): rule, folder, relative path and ./ prefix are written
 * as overrides in one undo step; global settings/config.jsonc are untouched. */
static int app_preferences_apply_doc(yamd_app *app, int rule, const char *folder_in,
                                     int relative, int dot_prefix) {
    char folder[1024];
    const char *f = folder_in ? folder_in : "";
    const char *p;
    size_t start = 0, len, n;
    yamd_image_doc_settings ov;
    int res;
    if (!app) return 0;
    if (yamd_doc_readonly(&app->doc)) {
        snprintf(app->message, sizeof app->message,
                 "%s", YAMD_T("Read-only mode: this command is unavailable"));
        return 0;
    }
    if (rule < YAMD_IMAGE_KEEP || rule > YAMD_IMAGE_UPLOAD) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid image save rule"));
        return 0;
    }
    while (f[start] == ' ' || f[start] == '\t') start++;
    for (p = f; *p; p++) {
        if (*p == '\r' || *p == '\n') {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid image folder"));
            return 0;
        }
    }
    len = strlen(f);
    while (len > start && (f[len - 1] == ' ' || f[len - 1] == '\t')) len--;
    n = len - start;
    if (n + 1 > sizeof folder) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("The image folder path is too long"));
        return 0;
    }
    memcpy(folder, f + start, n);
    folder[n] = '\0';
    memset(&ov, 0, sizeof ov);
    ov.rule_set = 1;
    ov.rule = rule;
    ov.folder_set = 1;
    snprintf(ov.folder, sizeof ov.folder, "%s", folder);
    ov.relative_set = 1;
    ov.relative = relative ? 1 : 0;
    ov.dot_prefix_set = 1;
    ov.dot_prefix = dot_prefix ? 1 : 0;
    res = yamd_image_set_doc_settings(&app->doc, &ov);
    if (res < 0) {
        snprintf(app->message, sizeof app->message,
                 "%s", YAMD_T("Cannot update document image settings"));
        return 0;
    }
    if (res == 0) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Document image settings unchanged"));
        return 0;
    }
    yamd_app_title(app);
    snprintf(app->message, sizeof app->message, "%s", YAMD_T("Document image settings saved"));
    return 1;
}

static int app_preferences_clear_doc(yamd_app *app) {
    yamd_image_doc_settings ov;
    int res;
    if (!app) return 0;
    if (yamd_doc_readonly(&app->doc)) {
        snprintf(app->message, sizeof app->message,
                 "%s", YAMD_T("Read-only mode: this command is unavailable"));
        return 0;
    }
    memset(&ov, 0, sizeof ov);
    res = yamd_image_set_doc_settings(&app->doc, &ov);
    if (res < 0) {
        snprintf(app->message, sizeof app->message,
                 "%s", YAMD_T("Cannot update document image settings"));
        return 0;
    }
    if (res == 0) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("No document image overrides to clear"));
        return 0;
    }
    yamd_app_title(app);
    snprintf(app->message, sizeof app->message, "%s", YAMD_T("Document image overrides cleared"));
    return 1;
}

/* Whether an upload can start with these settings: a custom/preset command,
 * or the built-in iPic URL-scheme bridge (which needs no command string). */
static int app_upload_configured(const yamd_settings *settings) {
    return settings &&
           (settings->image_upload_preset == YAMD_UPLOAD_PRESET_IPIC ||
            settings->image_upload_command[0] != '\0');
}

/* Writes the built-in test PNG into the config directory beside
 * config.jsonc. Returns 1 with the path in `out`. */
static int app_write_upload_test_image(yamd_app *app, char *out, size_t cap) {
    char def_cfg[1024], dir[1024];
    const char *cfg = app->settings_path;
    if (!cfg || !cfg[0]) {
        if (!yamd_settings_default_path(def_cfg, sizeof def_cfg)) return 0;
        cfg = def_cfg;
    }
    if (!yamd_image_path_dirname(cfg, dir, sizeof dir) || !dir[0]) return 0;
    if (snprintf(out, cap, "%s/upload-test.png", dir) >= (int)cap) return 0;
    return yamd_image_write_file(out, kUploadTestPng, sizeof kUploadTestPng, NULL, 0);
}

static void app_upload_preview(yamd_app *app, const char *path, char *out, size_t cap) {
    if (app->settings.image_upload_preset == YAMD_UPLOAD_PRESET_IPIC) {
        char url[4096];
        if (yamd_ipic_build_url(path && path[0] ? path : "",
                                "http://127.0.0.1:<port>/ipic-result", url, sizeof url))
            snprintf(out, cap, YAMD_T("iPic URL scheme: %s"), url);
        else
            snprintf(out, cap, "%s", YAMD_T("iPic URL scheme"));
        return;
    }
    if (!yamd_process_format_command(app->settings.image_upload_command,
                                      path && path[0] ? path : NULL, out, cap))
        snprintf(out, cap, "%s", app->settings.image_upload_command);
}

static int app_open_upload_confirm(yamd_app *app, const char *path) {
    app->shell.upload_confirm_open = true;
    app->shell.upload_confirm_result = 0;
    app_upload_preview(app, path, app->shell.upload_confirm_text,
                       sizeof app->shell.upload_confirm_text);
    return 1;
}

static int app_insert_md_image(yamd_app *app, const char *alt, const char *dest) {
    char safe_alt[512], text[2300];
    size_t a = 0, n = 0, start, end, i;
    if (!dest || !dest[0]) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("the image has no address"));
        return 0;
    }
    if (yamd_doc_readonly(&app->doc)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Read-only mode: this command is unavailable"));
        return 0;
    }
    if (alt) {
        for (i = 0; alt[i] && a + 1 < sizeof safe_alt; i++) {
            char c = alt[i];
            if (c == '\r' || c == '\n' || c == '\t') c = ' ';
            safe_alt[a++] = (c == ']' || c == '[') ? '_' : c;
        }
    }
    safe_alt[a] = '\0';
    if (snprintf(text, sizeof text, "![%s](%s)", safe_alt, dest) >= (int)sizeof text) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("the image path is too long"));
        return 0;
    }
    n = strlen(text);
    start = end = app->doc.caret;
    (void)yamd_doc_selection(&app->doc, &start, &end);
    yamd_doc_begin_transaction(&app->doc);
    if (!yamd_doc_replace(&app->doc, start, end, text, n)) {
        yamd_doc_end_transaction(&app->doc);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("the image could not be inserted"));
        return 0;
    }
    app->doc.caret = app->doc.anchor = start + n;
    yamd_doc_end_transaction(&app->doc);
    app->shell.image_selected = 0;
    yamd_app_title(app);
    return 1;
}

/* The base directory relative image destinations resolve against: the
 * document's folder extended by its front matter `typora-root-url` when set
 * (FR-IMG-006). Falls back to the working directory. */
static void app_image_base_dir(const yamd_doc *doc, char *out, size_t cap) {
    char root[1024];
    const char *text = NULL;
    size_t len = 0;
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (doc) {
        text = yamd_doc_text(doc);
        len = doc->len;
    }
    root[0] = '\0';
    if (text && len) (void)yamd_image_root_url(text, len, root, sizeof root);
    if (!yamd_image_base_dir(doc ? doc->path : NULL, root, out, cap)) snprintf(out, cap, ".");
}

/* The effective image settings for the active document: global defaults with
 * any front-matter overrides (rule, folder, relative path, ./ prefix). */
static void app_image_settings_for_doc(yamd_app *app, yamd_settings *out) {
    const char *text = app ? yamd_doc_text(&app->doc) : NULL;
    if (!app || !out) return;
    yamd_image_effective_settings(&app->settings, text ? text : "",
                                  text ? app->doc.len : 0, out);
}

static unsigned app_active_tab_id(const yamd_app *app) {
    if (!app || app->tab_count <= 0 || app->active_tab < 0 ||
        app->active_tab >= app->tab_count)
        return 0;
    return app->tabs[app->active_tab].id;
}

/* ---- background upload jobs (FR-IMG-008, docs/03 §3.9.13) --------------- */

typedef struct yamd_upload_job {
    int kind; /* 1 upload all local images, 2 insert with the upload rule, 3 test upload */
    int preset; /* YAMD_UPLOAD_PRESET_* chosen when the job was submitted */
    unsigned tab_id;
    char command[1024];
    yamd_upload_run_fn runner;
    void *runner_user;
    char (*paths)[1024];
    char (*urls)[1024];
    int total;
    volatile int done;
    volatile int cancel;
    int cancelled;
    int failed;
    char err[256];
} yamd_upload_job;

#if defined(_WIN32)
static int app_upload_flag_val(volatile int *flag) {
    return (int)InterlockedCompareExchange((volatile LONG *)(void *)flag, 0, 0);
}
static void app_upload_flag_set(volatile int *flag) {
    (void)InterlockedExchange((volatile LONG *)(void *)flag, 1);
}
static void app_upload_done_inc(volatile int *flag) {
    (void)InterlockedIncrement((volatile LONG *)(void *)flag);
}
#else
static int app_upload_flag_val(volatile int *flag) { return __atomic_load_n(flag, __ATOMIC_ACQUIRE); }
static void app_upload_flag_set(volatile int *flag) { __atomic_store_n(flag, 1, __ATOMIC_RELEASE); }
static void app_upload_done_inc(volatile int *flag) { (void)__atomic_add_fetch(flag, 1, __ATOMIC_RELEASE); }
#endif

static void app_upload_job_free(yamd_upload_job *job) {
    if (!job) return;
    free(job->paths);
    free(job->urls);
    free(job);
}

static int app_upload_cancelled(yamd_upload_job *job) {
    return job && app_upload_flag_val(&job->cancel);
}

static int app_upload_cancel_check(void *user) {
    return app_upload_cancelled((yamd_upload_job *)user);
}

/* Worker: runs the configured command once per unique local image path, with
 * the path as its argument, and keeps the trimmed stdout address. For the
 * built-in iPic preset with the default runner, the path goes through the
 * localhost URL-scheme bridge instead of a command line. The cancel flag is
 * checked before and after each item; the default command/bridge also polls it
 * while running so Cancel terminates the child or callback wait. */
static void app_upload_work(void *user) {
    yamd_upload_job *job = (yamd_upload_job *)user;
    int i;
    for (i = 0; i < job->total; i++) {
        char out[1024], err[256];
        int rc;
        if (app_upload_cancelled(job)) {
            job->cancelled = 1;
            break;
        }
        out[0] = '\0';
        err[0] = '\0';
        if (job->preset == YAMD_UPLOAD_PRESET_IPIC && job->runner == app_default_upload_run)
            rc = yamd_ipic_upload(job->paths[i], out, sizeof out, err, sizeof err, 30000,
                                  app_upload_cancel_check, job);
        else
            rc = job->runner(job->runner_user, job->command, job->paths[i], out, sizeof out, err,
                             sizeof err);
        if (app_upload_cancelled(job)) {
            job->cancelled = 1;
            break;
        }
        if (rc != 0) {
            job->failed = 1;
            snprintf(job->err, sizeof job->err, "%s",
                     err[0] ? err : YAMD_T("the upload command failed"));
            break;
        }
        app_trim_upload_out(out);
        if (!out[0]) {
            job->failed = 1;
            snprintf(job->err, sizeof job->err, "%s",
                     YAMD_T("the upload command returned no image address"));
            break;
        }
        snprintf(job->urls[i], 1024, "%s", out);
        app_upload_done_inc(&job->done);
    }
}

/* Collects the unique existing local image paths the active document
 * references, resolved through its base directory. Returns a malloc'd array
 * with `count_out` entries, or NULL when there are none (or on out of memory). */
static char (*app_collect_upload_paths(yamd_app *app, int *count_out))[1024] {
    yamd_image_refs refs;
    char base[1200], (*paths)[1024];
    const char *text;
    int i, j, count = 0;

    if (count_out) *count_out = 0;
    if (!app) return NULL;
    text = yamd_doc_text(&app->doc);
    app_image_base_dir(&app->doc, base, sizeof base);
    if (!yamd_image_collect_refs(base, text, app->doc.len, &refs)) return NULL;
    if (refs.count == 0) {
        yamd_image_refs_free(&refs);
        return NULL;
    }
    paths = (char (*)[1024])calloc((size_t)refs.count, 1024);
    if (!paths) {
        yamd_image_refs_free(&refs);
        return NULL;
    }
    for (i = 0; i < refs.count; i++) {
        const yamd_image_ref *ref = &refs.items[i];
        if (ref->is_remote || !ref->path[0]) continue;
        for (j = 0; j < count; j++)
            if (yamd_image_path_equal(paths[j], ref->path)) break;
        if (j < count) continue;
        snprintf(paths[count], 1024, "%s", ref->path);
        count++;
    }
    yamd_image_refs_free(&refs);
    if (count == 0) {
        free(paths);
        return NULL;
    }
    if (count_out) *count_out = count;
    return paths;
}

/* Submits one background upload job. `paths` is copied. Returns 1 when the job
 * was queued; 0 with app->message set otherwise. */
static int app_upload_submit(yamd_app *app, int kind, char (*paths)[1024], int count,
                             unsigned tab_id) {
    yamd_upload_job *job;
    int i;
    if (!app || count <= 0) return 0;
    if (app->upload_job) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("An upload is already running"));
        return 0;
    }
    job = (yamd_upload_job *)calloc(1, sizeof *job);
    if (!job) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
        return 0;
    }
    job->kind = kind;
    job->preset = app->settings.image_upload_preset;
    job->tab_id = tab_id;
    snprintf(job->command, sizeof job->command, "%s", app->settings.image_upload_command);
    if (app->upload_run) {
        job->runner = app->upload_run;
        job->runner_user = app->upload_run_user;
    } else {
        job->runner = app_default_upload_run;
        job->runner_user = job;
    }
    job->paths = (char (*)[1024])calloc((size_t)count, 1024);
    job->urls = (char (*)[1024])calloc((size_t)count, 1024);
    if (!job->paths || !job->urls) {
        app_upload_job_free(job);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
        return 0;
    }
    for (i = 0; i < count; i++) snprintf(job->paths[i], 1024, "%s", paths[i]);
    job->total = count;
    if (!app->upload_tasks) app->upload_tasks = yamd_task_queue_new();
    if (!app->upload_tasks ||
        !yamd_task_queue_submit(app->upload_tasks, app_upload_work, job)) {
        app_upload_job_free(job);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("cannot start the upload"));
        return 0;
    }
    app->upload_job = job;
    if (kind == 3)
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Testing upload..."));
    else
        snprintf(app->message, sizeof app->message, YAMD_T("Uploading %d image%s..."), count,
                 count == 1 ? "" : YAMD_T("s"));
    return 1;
}

static int app_upload_submit_one(yamd_app *app, int kind, const char *path, unsigned tab_id) {
    char (*paths)[1024] = (char (*)[1024])calloc(1, 1024);
    int ok;
    if (!paths) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
        return 0;
    }
    snprintf(paths[0], 1024, "%s", path ? path : "");
    ok = app_upload_submit(app, kind, paths, 1, tab_id);
    free(paths);
    return ok;
}

/* Finds the document whose tab id is `tab_id` (active or background tab). */
static yamd_doc *app_find_doc_by_tab(yamd_app *app, unsigned tab_id, int *is_active) {
    int i;
    if (is_active) *is_active = 0;
    if (!app || !tab_id) return NULL;
    for (i = 0; i < app->tab_count; i++) {
        if (app->tabs[i].id != tab_id) continue;
        if (i == app->active_tab) {
            if (is_active) *is_active = 1;
            return &app->doc;
        }
        return &app->tabs[i].doc;
    }
    return NULL;
}

/* Applies a finished upload to its document: re-collects the current image
 * references (the document may have been edited while the command ran) and
 * replaces every local destination whose resolved path was uploaded with the
 * returned address, from the end backwards in one undo transaction. */
static void app_upload_apply(yamd_app *app, const yamd_upload_job *job) {
    yamd_doc *doc;
    yamd_image_refs refs;
    char base[1200];
    const char *text;
    char (*dests)[1024] = NULL;
    size_t *starts = NULL, *ends = NULL;
    int is_active = 0, i, j, matches = 0, replaced = 0, ok = 1;

    if (job->cancelled) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Upload cancelled"));
        return;
    }
    if (job->failed) {
        if (job->kind == 3) {
            snprintf(app->message, sizeof app->message, YAMD_T("Test upload failed: %s"),
                     job->err[0] ? job->err : YAMD_T("the upload command failed"));
            app->shell.upload_result_open = true;
            app->shell.upload_result_ok = 0;
            snprintf(app->shell.upload_result_text, sizeof app->shell.upload_result_text, "%s",
                     app->message);
        } else {
            snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                     job->err[0] ? job->err : YAMD_T("the upload command failed"));
        }
        yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
        return;
    }
    if (job->kind == 3) {
        snprintf(app->last_upload_url, sizeof app->last_upload_url, "%s", job->urls[0]);
        snprintf(app->message, sizeof app->message, YAMD_T("Test upload OK: %s"), job->urls[0]);
        app->shell.upload_result_open = true;
        app->shell.upload_result_ok = 1;
        snprintf(app->shell.upload_result_text, sizeof app->shell.upload_result_text,
                 YAMD_T("Upload succeeded:\n%s"), job->urls[0]);
        return;
    }
    doc = app_find_doc_by_tab(app, job->tab_id, &is_active);
    if (!doc) {
        snprintf(app->message, sizeof app->message,
                 "%s", YAMD_T("The document for the upload was closed"));
        return;
    }
    if (yamd_doc_readonly(doc)) {
        snprintf(app->message, sizeof app->message,
                 "%s", YAMD_T("Read-only mode: this command is unavailable"));
        return;
    }
    text = yamd_doc_text(doc);
    app_image_base_dir(doc, base, sizeof base);
    if (!yamd_image_collect_refs(base, text, doc->len, &refs)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("cannot read the document images"));
        return;
    }
    if (refs.count > 0) {
        dests = (char (*)[1024])calloc((size_t)refs.count, 1024);
        starts = (size_t *)calloc((size_t)refs.count, sizeof *starts);
        ends = (size_t *)calloc((size_t)refs.count, sizeof *ends);
        if (!dests || !starts || !ends) ok = 0;
    }
    if (ok && refs.count > 0 && starts && ends && dests) {
        for (i = refs.count - 1; i >= 0; i--) {
            const yamd_image_ref *ref = &refs.items[i];
            int found = -1;
            if (ref->is_remote || !ref->path[0]) continue;
            for (j = 0; j < job->total; j++)
                if (yamd_image_path_equal(job->paths[j], ref->path)) {
                    found = j;
                    break;
                }
            if (found < 0 || !job->urls[found][0]) continue;
            if (strcmp(ref->url, job->urls[found]) == 0) continue;
            starts[matches] = ref->start;
            ends[matches] = ref->end;
            snprintf(dests[matches], 1024, "%s", job->urls[found]);
            matches++;
        }
    }
    if (!ok) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
    } else if (matches > 0) {
        yamd_doc_begin_transaction(doc);
        for (i = 0; i < matches; i++) {
            if (!yamd_doc_replace(doc, starts[i], ends[i], dests[i], strlen(dests[i]))) {
                ok = 0;
                break;
            }
            replaced++;
        }
        yamd_doc_end_transaction(doc);
    }
    if (ok) {
        if (replaced > 0 && is_active) yamd_app_title(app);
        if (job->kind == 2)
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Uploaded image"));
        else
            snprintf(app->message, sizeof app->message, YAMD_T("Uploaded %d image%s"), job->total,
                     job->total == 1 ? "" : YAMD_T("s"));
    }
    free(dests);
    free(starts);
    free(ends);
    yamd_image_refs_free(&refs);
}

/* Drains finished background upload jobs once per frame. */
static void app_upload_poll(yamd_app *app) {
    void *user;
    if (!app || !app->upload_tasks) return;
    while (yamd_task_queue_poll(app->upload_tasks, &user)) {
        yamd_upload_job *job = (yamd_upload_job *)user;
        if (job == app->upload_job) {
            app->upload_job = NULL;
            app_upload_apply(app, job);
        }
        app_upload_job_free(job);
    }
}

static void app_upload_shutdown(yamd_app *app) {
    void *user;
    if (!app) return;
    if (app->upload_job) app_upload_flag_set(&app->upload_job->cancel);
    if (app->upload_tasks) {
        (void)yamd_task_queue_wait_idle(app->upload_tasks);
        while (yamd_task_queue_poll(app->upload_tasks, &user))
            app_upload_job_free((yamd_upload_job *)user);
        yamd_task_queue_free(app->upload_tasks);
        app->upload_tasks = NULL;
    }
    app->upload_job = NULL;
}

int yamd_app_upload_progress(const yamd_app *app, int *done, int *total) {
    yamd_upload_job *job;
    int d;
    if (done) *done = 0;
    if (total) *total = 0;
    if (!app || !app->upload_job) return 0;
    job = app->upload_job;
    d = app_upload_flag_val(&job->done);
    if (d > job->total) d = job->total;
    if (d < 0) d = 0;
    if (done) *done = d;
    if (total) *total = job->total;
    return 1;
}

int yamd_app_cancel_upload(yamd_app *app) {
    if (!app || !app->upload_job) return 0;
    app_upload_flag_set(&app->upload_job->cancel);
    return 1;
}

void yamd_app_flush_upload(yamd_app *app) {
    if (!app) return;
    if (app->upload_tasks) (void)yamd_task_queue_wait_idle(app->upload_tasks);
    app_upload_poll(app);
}

const char *yamd_app_last_upload_url(const yamd_app *app) {
    return app ? app->last_upload_url : "";
}

/* ---- background export jobs (FR-IO-002, docs/03 §3.9.11) ---------------- */

typedef struct yamd_export_job {
    char *text; /* document snapshot the worker renders; owned */
    size_t text_len;
    char path[1024];
    char name[256];
    yamd_export_options opts;
    char title[256];
    char base_dir[1024];
    char themes_dir[1024];
    char theme_name[64];
    int remember; /* a successful export becomes the saved last export */
    /* A private chain over the view's faces for this worker: lookups bump only
     * this chain's miss counter while the UI thread keeps painting. */
    yamd_font_chain *font_chain;
    /* Image exports render the selected source range when there is one
     * (FR-IO-003 / NFR-PERF-039); 0/0 exports the whole document. */
    size_t range_start, range_end;
    int crop_selection; /* image selection: crop output to selected pixels */
    int dark;
    int remote_images;
    char cache_dir[1024];
    yamd_export_gate_fn gate;
    void *gate_user;
    /* External command export (FR-IO-007): command template, document folder
     * and the temporary files already shown in the confirmed command line. */
    int external;
    char ext_command[1024];
    char ext_doc_dir[1024];
    char ext_input[1200];
    char ext_output_temp[1200];
    yamd_external_run_fn ext_run;
    void *ext_run_user;
    volatile int progress; /* 0..100 */
    volatile int cancel;
    int ok;
    int cancelled;
    char err[256];
} yamd_export_job;

static void app_export_job_free(yamd_export_job *job) {
    if (!job) return;
    yamd_font_chain_free(job->font_chain);
    free(job->text);
    free(job);
}

static int app_export_cancel_check(void *user) {
    yamd_export_job *job = (yamd_export_job *)user;
    return job && app_upload_flag_val(&job->cancel);
}

static void app_export_progress_set(yamd_export_job *job, int value) {
#if defined(_WIN32)
    (void)InterlockedExchange((volatile LONG *)(void *)&job->progress, (LONG)value);
#else
    __atomic_store_n(&job->progress, value, __ATOMIC_RELEASE);
#endif
}

/* Worker: renders the document from the snapshot (theme CSS read from the
 * cascade on this thread for HTML; layout, fonts and images for PDF), polls
 * the cancel flag and the test gate, then writes atomically; a cancel before
 * the replace leaves the target alone. */
static void app_export_work(void *user) {
    yamd_export_job *job = (yamd_export_job *)user;
    yamd_html_export_options ho;
    char *css = NULL, *html = NULL;
    size_t css_len = 0, html_len = 0;
    char err[256];

    err[0] = '\0';
    if (job->external) {
        app_export_progress_set(job, 10);
        if (app_export_cancel_check(job)) {
            job->cancelled = 1;
            return;
        }
        if (!yamd_external_export(job->text, job->text_len, job->ext_command, job->ext_doc_dir,
                                  job->path, job->ext_input, job->ext_output_temp,
                                  YAMD_EXTERNAL_TIMEOUT_MS, app_export_cancel_check, job,
                                  job->ext_run, job->ext_run_user, err, sizeof err)) {
            if (app_export_cancel_check(job) || strcmp(err, "cancelled") == 0) {
                job->cancelled = 1;
                app_export_progress_set(job, 100);
                return;
            }
            snprintf(job->err, sizeof job->err, "%s",
                     err[0] ? err : YAMD_T("the external command failed"));
            app_export_progress_set(job, 100);
            return;
        }
        job->ok = 1;
        app_export_progress_set(job, 100);
        return;
    }
    if (job->opts.format == YAMD_EXPORT_PDF) {
        yamd_pdf_options po;
        yamd_image_cache *cache = NULL;
        unsigned char *pdf = NULL;
        size_t pdf_len = 0;
        int ok;
        yamd_pdf_options_init(&po);
        po.paper = job->opts.pdf_paper;
        po.margins = job->opts.pdf_margins;
        po.page_break_before_h1 = job->opts.pdf_page_break_h1 ? 1 : 0;
        po.bookmarks = job->opts.pdf_bookmarks ? 1 : 0;
        po.header = job->opts.pdf_header[0] ? job->opts.pdf_header : NULL;
        po.footer = job->opts.pdf_footer[0] ? job->opts.pdf_footer : NULL;
        po.title = job->opts.pdf_title[0] ? job->opts.pdf_title : job->title;
        po.author = job->opts.pdf_author[0] ? job->opts.pdf_author : NULL;
        po.subject = job->opts.pdf_subject[0] ? job->opts.pdf_subject : NULL;
        po.keywords = job->opts.pdf_keywords[0] ? job->opts.pdf_keywords : NULL;
        po.dark = job->dark;
        po.strict = job->opts.strict ? 1 : 0;
        po.base_dir = job->base_dir[0] ? job->base_dir : NULL;
        po.themes_dir = job->themes_dir[0] ? job->themes_dir : NULL;
        po.theme_name = job->theme_name[0] ? job->theme_name : NULL;
        cache = yamd_image_cache_new();
        if (cache) {
            if (job->base_dir[0]) (void)yamd_image_cache_set_base_dir(cache, job->base_dir);
            if (job->cache_dir[0]) yamd_image_cache_set_cache_dir(cache, job->cache_dir);
            yamd_image_cache_set_remote(cache, job->remote_images);
        }
        app_export_progress_set(job, 20);
        ok = yamd_export_pdf(job->text ? job->text : "", job->text_len, &po, job->font_chain,
                             cache, app_export_cancel_check, job, &pdf, &pdf_len, err,
                             sizeof err);
        yamd_image_cache_free(cache);
        if (!ok) {
            free(pdf);
            if (app_export_cancel_check(job) || strcmp(err, "cancelled") == 0) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 60);
        if (app_export_cancel_check(job) || (job->gate && job->gate(job->gate_user))) {
            free(pdf);
            job->cancelled = 1;
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 70);
        if (!yamd_export_write_file((const char *)pdf, pdf_len, job->path,
                                    app_export_cancel_check, job, err, sizeof err)) {
            free(pdf);
            if (app_export_cancel_check(job)) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        free(pdf);
        job->ok = 1;
        app_export_progress_set(job, 100);
        return;
    }
    if (job->opts.format == YAMD_EXPORT_IMAGE) {
        yamd_image_export_options io;
        yamd_image_cache *cache = NULL;
        yamd_image_page *pages = NULL;
        int page_count = 0, ok, pi, written = 0;
        yamd_image_export_options_init(&io);
        io.width = job->opts.image_width;
        io.font_size = job->opts.image_font_size;
        io.quality = job->opts.image_quality;
        io.format = job->opts.image_format;
        io.dark = job->dark;
        io.strict = job->opts.strict ? 1 : 0;
        io.range_start = job->range_start;
        io.range_end = job->range_end;
        io.crop_selection = job->crop_selection;
        io.base_dir = job->base_dir[0] ? job->base_dir : NULL;
        io.themes_dir = job->themes_dir[0] ? job->themes_dir : NULL;
        io.theme_name = job->theme_name[0] ? job->theme_name : NULL;
        cache = yamd_image_cache_new();
        if (cache) {
            if (job->cache_dir[0]) yamd_image_cache_set_cache_dir(cache, job->cache_dir);
            yamd_image_cache_set_remote(cache, job->remote_images);
        }
        app_export_progress_set(job, 20);
        ok = yamd_export_image_pages(job->text ? job->text : "", job->text_len, &io,
                                     job->font_chain, cache, app_export_cancel_check, job,
                                     &pages, &page_count, err, sizeof err);
        yamd_image_cache_free(cache);
        if (!ok) {
            yamd_image_pages_free(pages, page_count);
            if (app_export_cancel_check(job) || strcmp(err, "cancelled") == 0) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 60);
        if (app_export_cancel_check(job) || (job->gate && job->gate(job->gate_user))) {
            yamd_image_pages_free(pages, page_count);
            job->cancelled = 1;
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 70);
        for (pi = 0; pi < page_count; pi++) {
            char dest[1400];
            if (!yamd_image_page_path(job->path, pi, page_count, dest, sizeof dest)) {
                snprintf(err, sizeof err, "%s", YAMD_T("export path is too long"));
                ok = 0;
                break;
            }
            if (!yamd_export_write_file((const char *)pages[pi].data, pages[pi].len, dest,
                                        app_export_cancel_check, job, err, sizeof err)) {
                ok = 0;
                break;
            }
            written++;
        }
        if (!ok) {
            int k;
            for (k = 0; k < written; k++) {
                char dp[1400];
                if (yamd_image_page_path(job->path, k, page_count, dp, sizeof dp)) remove(dp);
            }
            yamd_image_pages_free(pages, page_count);
            if (app_export_cancel_check(job) || strcmp(err, "cancelled") == 0) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        if (page_count > 1) {
            char first[1400];
            if (yamd_image_page_path(job->path, 0, page_count, first, sizeof first)) {
                const char *b = yamd_file_base_name(first);
                snprintf(job->name, sizeof job->name, YAMD_T("%s (+%d more)"), b, page_count - 1);
            }
        }
        yamd_image_pages_free(pages, page_count);
        job->ok = 1;
        app_export_progress_set(job, 100);
        return;
    }
    if (job->opts.format == YAMD_EXPORT_DOCX || job->opts.format == YAMD_EXPORT_ODT ||
        job->opts.format == YAMD_EXPORT_EPUB) {
        unsigned char *bytes = NULL;
        size_t bytes_len = 0;
        int ok;
        app_export_progress_set(job, 20);
        const char *img_dir = job->base_dir[0] ? job->base_dir : NULL;
        if (job->opts.format == YAMD_EXPORT_DOCX)
            ok = yamd_export_docx_in_dir(job->text ? job->text : "", job->text_len,
                                         job->opts.strict ? 1 : 0, img_dir, &bytes,
                                         &bytes_len, err, sizeof err);
        else if (job->opts.format == YAMD_EXPORT_ODT)
            ok = yamd_export_odt_in_dir(job->text ? job->text : "", job->text_len,
                                        job->opts.strict ? 1 : 0, img_dir, &bytes,
                                        &bytes_len, err, sizeof err);
        else
            ok = yamd_export_epub_in_dir(job->text ? job->text : "", job->text_len,
                                         job->opts.strict ? 1 : 0, img_dir, &bytes,
                                         &bytes_len, err, sizeof err);
        if (!ok) {
            free(bytes);
            if (app_export_cancel_check(job) || strcmp(err, "cancelled") == 0) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 60);
        if (app_export_cancel_check(job) || (job->gate && job->gate(job->gate_user))) {
            free(bytes);
            job->cancelled = 1;
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 70);
        if (!yamd_export_write_file((const char *)bytes, bytes_len, job->path,
                                    app_export_cancel_check, job, err, sizeof err)) {
            free(bytes);
            if (app_export_cancel_check(job)) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        free(bytes);
        job->ok = 1;
        app_export_progress_set(job, 100);
        return;
    }
    if (job->opts.format == YAMD_EXPORT_LATEX) {
        char *tex = NULL;
        size_t tex_len = 0;
        int ok;
        app_export_progress_set(job, 20);
        ok = yamd_export_latex(job->text ? job->text : "", job->text_len,
                               job->opts.strict ? 1 : 0, &tex, &tex_len, err, sizeof err);
        if (!ok) {
            free(tex);
            if (app_export_cancel_check(job) || strcmp(err, "cancelled") == 0) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 60);
        if (app_export_cancel_check(job) || (job->gate && job->gate(job->gate_user))) {
            free(tex);
            job->cancelled = 1;
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 70);
        if (!yamd_export_write_file(tex, tex_len, job->path, app_export_cancel_check, job, err,
                                    sizeof err)) {
            free(tex);
            if (app_export_cancel_check(job)) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        free(tex);
        job->ok = 1;
        app_export_progress_set(job, 100);
        return;
    }
    if (job->opts.format == YAMD_EXPORT_RTF || job->opts.format == YAMD_EXPORT_MEDIAWIKI) {
        char *text = NULL;
        size_t text_len = 0;
        int ok;
        app_export_progress_set(job, 20);
        if (job->opts.format == YAMD_EXPORT_RTF)
            ok = yamd_export_rtf(job->text ? job->text : "", job->text_len,
                                 job->opts.strict ? 1 : 0, &text, &text_len, err, sizeof err);
        else
            ok = yamd_export_mediawiki(job->text ? job->text : "", job->text_len,
                                       job->opts.strict ? 1 : 0, &text, &text_len, err,
                                       sizeof err);
        if (!ok) {
            free(text);
            if (app_export_cancel_check(job) || strcmp(err, "cancelled") == 0) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 60);
        if (app_export_cancel_check(job) || (job->gate && job->gate(job->gate_user))) {
            free(text);
            job->cancelled = 1;
            app_export_progress_set(job, 100);
            return;
        }
        app_export_progress_set(job, 70);
        if (!yamd_export_write_file(text, text_len, job->path, app_export_cancel_check, job, err,
                                    sizeof err)) {
            free(text);
            if (app_export_cancel_check(job)) {
                job->cancelled = 1;
            } else {
                job->ok = 0;
                snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            }
            app_export_progress_set(job, 100);
            return;
        }
        free(text);
        job->ok = 1;
        app_export_progress_set(job, 100);
        return;
    }
    if (job->opts.format != YAMD_EXPORT_HTML) {
        job->ok = 0;
        snprintf(job->err, sizeof job->err, "%s", YAMD_T("export format is not available"));
        app_export_progress_set(job, 100);
        return;
    }
    app_export_progress_set(job, 5);
    yamd_html_export_options_init(&ho);
    ho.title = job->title;
    ho.outline = job->opts.outline ? 1 : 0;
    ho.embed_images = job->opts.embed_images ? 1 : 0;
    ho.strict = job->opts.strict ? 1 : 0;
    ho.preserve_softbreak = job->opts.preserve_softbreak ? 1 : 0;
    ho.preserve_spaces = job->opts.preserve_spaces ? 1 : 0;
    ho.inline_math_off = job->opts.inline_math_off ? 1 : 0;
    ho.math_paren = job->opts.math_paren ? 1 : 0;
    ho.head_extra = job->opts.head_extra[0] ? job->opts.head_extra : NULL;
    ho.body_extra = job->opts.body_extra[0] ? job->opts.body_extra : NULL;
    {
        yamd_theme html_theme;
        yamd_theme_init(&html_theme, job->dark ? YAMD_THEME_DARK : YAMD_THEME_LIGHT);
        if (job->themes_dir[0]) {
            const char *tname = job->theme_name[0] ? job->theme_name : NULL;
            (void)yamd_theme_load_cascade(&html_theme, job->themes_dir, tname);
        }
        ho.theme = &html_theme;
        if (job->opts.embed_images && job->base_dir[0]) ho.base_dir = job->base_dir;
        if (job->opts.include_theme && job->themes_dir[0] &&
            yamd_theme_read_cascade(job->themes_dir, job->theme_name, &css, &css_len))
            ho.css = css;
        app_export_progress_set(job, 30);
        if (app_export_cancel_check(job)) {
            job->cancelled = 1;
            free(css);
            app_export_progress_set(job, 100);
            return;
        }
        if (!yamd_export_html(job->text ? job->text : "", job->text_len, &ho, &html, &html_len,
                              err, sizeof err)) {
            free(css);
            job->ok = 0;
            snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
            app_export_progress_set(job, 100);
            return;
        }
    }
    free(css);
    app_export_progress_set(job, 50);
    if (app_export_cancel_check(job) || (job->gate && job->gate(job->gate_user))) {
        free(html);
        job->cancelled = 1;
        app_export_progress_set(job, 100);
        return;
    }
    app_export_progress_set(job, 70);
    if (!yamd_export_write_file(html, html_len, job->path, app_export_cancel_check, job, err,
                                sizeof err)) {
        free(html);
        if (app_export_cancel_check(job)) {
            job->cancelled = 1;
        } else {
            job->ok = 0;
            snprintf(job->err, sizeof job->err, "%s", err[0] ? err : YAMD_T("export failed"));
        }
        app_export_progress_set(job, 100);
        return;
    }
    free(html);
    job->ok = 1;
    app_export_progress_set(job, 100);
}

/* Builds a job from the active document's text snapshot and export options.
 * Returns NULL on out of memory. */
static yamd_export_job *app_export_job_new(yamd_app *app, const char *path,
                                           const yamd_export_options *o, int remember) {
    yamd_export_job *job;
    const char *text, *base;
    char *dot;
    size_t len;

    if (!app || !path || !path[0] || !o) return NULL;
    {
        int visible = app->shell.export_visible;
        size_t copy_start = 0, copy_len;
        if (visible) app->shell.export_visible = 0;
        job = (yamd_export_job *)calloc(1, sizeof *job);
        if (!job) return NULL;
        text = yamd_doc_text(&app->doc);
        len = text ? app->doc.len : 0;
        copy_len = len;
        if (visible) {
            size_t vs = 0, ve = 0;
            if (!yamd_doc_view_visible_range(&app->shell.view, &vs, &ve) || vs >= ve ||
                ve > len) {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("No visible range to export"));
                free(job);
                return NULL;
            }
            copy_start = vs;
            copy_len = ve - vs;
        }
        job->text = (char *)malloc(copy_len + 1);
        if (!job->text) {
            free(job);
            return NULL;
        }
        if (copy_len) memcpy(job->text, text + copy_start, copy_len);
        job->text[copy_len] = '\0';
        job->text_len = copy_len;
        snprintf(job->path, sizeof job->path, "%s", path);
        snprintf(job->name, sizeof job->name, "%s", yamd_file_base_name(path));
        if (!visible && o->format == YAMD_EXPORT_IMAGE &&
            app->shell.view.sel_end > app->shell.view.sel_start &&
            app->shell.view.sel_end <= len) {
            job->range_start = app->shell.view.sel_start;
            job->range_end = app->shell.view.sel_end;
            job->crop_selection = 1;
        }
    }
    job->opts = *o;
    job->opts.preserve_softbreak = app->settings.export_preserve_softbreak ? 1 : 0;
    job->opts.preserve_spaces = app->settings.export_preserve_spaces ? 1 : 0;
    job->opts.inline_math_off = app->settings.markdown_inline_math ? 0 : 1;
    job->opts.math_paren = app->settings.math_paren ? 1 : 0;
    job->remember = remember ? 1 : 0;
    base = app->doc.path ? yamd_file_base_name(app->doc.path) : YAMD_T("Untitled");
    snprintf(job->title, sizeof job->title, "%s", base);
    dot = strrchr(job->title, '.');
    if (dot && dot != job->title) *dot = '\0';
    if (app->doc.path && app->doc.path[0])
        (void)yamd_workspace_root_from_document(app->doc.path, job->base_dir,
                                               sizeof job->base_dir);
    if (app->settings_path[0])
        (void)yamd_theme_dir_from_config(app->settings_path, job->themes_dir,
                                         sizeof job->themes_dir);
    if (app->view_fonts) {
        int k, n = yamd_font_chain_count(app->view_fonts);
        job->font_chain = yamd_font_chain_new();
        if (job->font_chain) {
            for (k = 0; k < n; k++) {
                const yamd_face *face = yamd_font_chain_face_at(app->view_fonts, k);
                if (face) (void)yamd_font_chain_add(job->font_chain, face);
            }
        }
    }
    job->dark = app->shell.dark ? 1 : 0;
    job->remote_images = app->settings.remote_images ? 1 : 0;
    snprintf(job->cache_dir, sizeof job->cache_dir, "%s", app->settings.cache_dir);
    if (o->theme[0]) {
        snprintf(job->theme_name, sizeof job->theme_name, "%s", o->theme);
    } else {
        const char *name = app->shell.dark ? app->settings.dark_theme : app->settings.light_theme;
        if (!name[0])
            name = yamd_theme_default_name(app->shell.dark ? YAMD_THEME_DARK
                                                           : YAMD_THEME_LIGHT);
        snprintf(job->theme_name, sizeof job->theme_name, "%s", name);
    }
    return job;
}

/* Validates the format and theme name before an export starts; sets
 * app->message on failure. */
static int app_export_validate(yamd_app *app, const yamd_export_options *o) {
    char cleaned[64];
    if (!yamd_export_format_available(o->format)) {
        const char *label = yamd_export_format_label(o->format);
        snprintf(app->message, sizeof app->message, YAMD_T("%s export is not available yet"),
                 label ? YAMD_T(label) : YAMD_T("This"));
        return 0;
    }
    if (o->theme[0] && !yamd_settings_clean_theme_name(o->theme, cleaned, sizeof cleaned)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid export theme name"));
        return 0;
    }
    if (o->format == YAMD_EXPORT_IMAGE && o->image_format != YAMD_IMAGE_FORMAT_PNG &&
        o->image_format != YAMD_IMAGE_FORMAT_JPEG) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid image format"));
        return 0;
    }
    return 1;
}

/* Hands a prepared job to the export worker queue. Frees the job on failure. */
static int app_export_submit_job(yamd_app *app, yamd_export_job *job) {
    job->gate = app->export_gate;
    job->gate_user = app->export_gate_user;
    if (!app->export_tasks) app->export_tasks = yamd_task_queue_new();
    if (!app->export_tasks ||
        !yamd_task_queue_submit(app->export_tasks, app_export_work, job)) {
        app_export_job_free(job);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("cannot start the export"));
        return 0;
    }
    app->export_job = job;
    snprintf(app->message, sizeof app->message, YAMD_T("Exporting %s..."), job->name);
    return 1;
}

/* Export with last settings (FR-IO-010, docs/03 §3.9.11): reuses the saved
 * last-export format and options with the document's front matter applied.
 * Writes straight to the default export folder when the target does not exist
 * yet, otherwise opens the save picker. Returns 1 when accepted. */
static int app_export_last_start(yamd_app *app) {
    char path[1200];
    if (!app) return 0;
    if (app->export_job) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("An export is already running"));
        return 0;
    }
    app_export_effective(app, &app->settings.export_opts, &app->shell.export_work);
    if (!app_export_validate(app, &app->shell.export_work)) return 0;
    if (app_export_default_path(app, &app->shell.export_work, path, sizeof path) &&
        !app_path_exists(path)) {
        return app_export_start(app, path, &app->shell.export_work, 0);
    }
    app->shell.export_remember = 0;
    return app_open_export_picker(app);
}

/* An Export menu item (FR-IO-010): starts an export of one format using the
 * saved export options, with the save picker and the result remembered as
 * the last export on success. Hidden items refuse with a message. */
static int app_export_format_start(yamd_app *app, int format) {
    if (!app || format < 0 || format >= YAMD_EXPORT_FORMAT_COUNT) return 0;
    if (app->export_job) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("An export is already running"));
        return 0;
    }
    if (!yamd_export_menu_is_shown(&app->settings.export_menu, format)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Export item is hidden"));
        return 0;
    }
    app_export_effective(app, &app->settings.export_opts, &app->shell.export_work);
    app->shell.export_work.format = format;
    if (!app_export_validate(app, &app->shell.export_work)) return 0;
    app->shell.export_visible = 0;
    app->shell.export_remember = 1;
    return app_open_export_picker(app);
}

/* Queues a background export of the active document. Returns 1 when the job
 * was queued; 0 with app->message set otherwise. */
static int app_export_start(yamd_app *app, const char *path, const yamd_export_options *o,
                            int remember) {
    yamd_export_job *job;

    if (!app || !path || !path[0] || !o) return 0;
    if (app->export_job) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("An export is already running"));
        return 0;
    }
    if (!app_export_validate(app, o)) return 0;
    job = app_export_job_new(app, path, o, remember);
    if (!job) {
        if (!app->message[0]) snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
        return 0;
    }
    return app_export_submit_job(app, job);
}

/* Validates the configured external command template and sets app->message
 * when it cannot run (FR-IO-007). */
static int app_external_command_ok(yamd_app *app) {
    const char *c = app->settings.export_command;
    const char *p;
    if (!c[0]) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("No external command configured"));
        return 0;
    }
    for (p = c; *p; p++) {
        if (*p == '\r' || *p == '\n') {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Invalid external command"));
            return 0;
        }
    }
    return 1;
}

/* Prepares an external command export (FR-IO-007): snapshots the document,
 * fixes the temporary input/output paths so the confirmation preview and the
 * executed line match, and either shows the first-run confirmation or queues
 * the job. Returns 1 when the request was accepted. */
static int app_external_start(yamd_app *app, const char *path) {
    yamd_export_job *job;
    char preview[4096];

    if (!app || !path || !path[0]) return 0;
    if (app->export_job || app->external_pending_job) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("An export is already running"));
        return 0;
    }
    if (!app_external_command_ok(app)) return 0;
    job = app_export_job_new(app, path, &app->settings.export_opts, 0);
    if (!job) {
        if (!app->message[0]) snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
        return 0;
    }
    job->external = 1;
    snprintf(job->ext_command, sizeof job->ext_command, "%s", app->settings.export_command);
    job->ext_run = app->external_run;
    job->ext_run_user = app->external_run_user;
    job->ext_doc_dir[0] = '\0';
    if (app->doc.path && app->doc.path[0]) {
        if (!yamd_image_path_dirname(app->doc.path, job->ext_doc_dir, sizeof job->ext_doc_dir))
            job->ext_doc_dir[0] = '\0';
    } else if (!yamd_image_path_dirname(path, job->ext_doc_dir, sizeof job->ext_doc_dir)) {
        job->ext_doc_dir[0] = '\0';
    }
    if (!job->ext_doc_dir[0]) snprintf(job->ext_doc_dir, sizeof job->ext_doc_dir, ".");
    if (!yamd_external_temp_paths(path, job->ext_input, sizeof job->ext_input,
                                  job->ext_output_temp, sizeof job->ext_output_temp)) {
        app_export_job_free(job);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("The output path is too long"));
        return 0;
    }
    if (!yamd_process_format_external(job->ext_command, job->ext_input, job->ext_output_temp,
                                      job->ext_doc_dir, preview, sizeof preview)) {
        app_export_job_free(job);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("The external command line is too long"));
        return 0;
    }
    if (!app->settings.export_command_confirmed) {
        app->external_pending_job = job;
        app->shell.external_confirm_open = true;
        app->shell.external_confirm_result = 0;
        snprintf(app->shell.external_confirm_text, sizeof app->shell.external_confirm_text, "%s",
                 preview);
        return 1;
    }
    return app_export_submit_job(app, job);
}

/* Applies the first-run confirmation result (NFR-SEC-003). Accepting records
 * the confirmation in config.jsonc and queues the prepared job; cancelling
 * drops it without running anything. */
static void app_external_confirm_finish(yamd_app *app, int accepted) {
    yamd_export_job *job = app->external_pending_job;
    if (!job) return;
    app->external_pending_job = NULL;
    if (!accepted) {
        app_export_job_free(job);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("External command cancelled"));
        return;
    }
    app->settings.export_command_confirmed = 1;
    if (app->settings_path[0] && !yamd_settings_save(&app->settings, app->settings_path))
        yamd_log_write(YAMD_LOG_WARN, "cannot write %s", app->settings_path);
    (void)app_export_submit_job(app, job);
}

/* Applies a finished export job to the app: status message, error log, and
 * on success the remembered last-export settings (config.jsonc). */
static void app_export_apply(yamd_app *app, yamd_export_job *job) {
    if (job->cancelled) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Export cancelled"));
        return;
    }
    if (!job->ok) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                 job->err[0] ? job->err : YAMD_T("Export failed"));
        yamd_log_write(YAMD_LOG_ERROR, "%s", app->message);
        return;
    }
    snprintf(app->message, sizeof app->message, YAMD_T("Exported %s"), job->name);
    if (job->remember) {
        app->settings.export_opts = job->opts;
        if (app->settings_path[0] && !yamd_settings_save(&app->settings, app->settings_path))
            yamd_log_write(YAMD_LOG_WARN, "cannot write %s", app->settings_path);
    }
}

/* Drains finished background export jobs once per frame. */
static void app_export_poll(yamd_app *app) {
    void *user;
    if (!app || !app->export_tasks) return;
    while (yamd_task_queue_poll(app->export_tasks, &user)) {
        yamd_export_job *job = (yamd_export_job *)user;
        if (job == app->export_job) {
            app->export_job = NULL;
            app_export_apply(app, job);
        }
        app_export_job_free(job);
    }
}

static void app_export_shutdown(yamd_app *app) {
    void *user;
    if (!app) return;
    if (app->export_job) app_upload_flag_set(&app->export_job->cancel);
    if (app->export_tasks) {
        (void)yamd_task_queue_wait_idle(app->export_tasks);
        while (yamd_task_queue_poll(app->export_tasks, &user))
            app_export_job_free((yamd_export_job *)user);
        yamd_task_queue_free(app->export_tasks);
        app->export_tasks = NULL;
    }
    app->export_job = NULL;
    if (app->external_pending_job) {
        app_export_job_free(app->external_pending_job);
        app->external_pending_job = NULL;
    }
}

int yamd_app_export_progress(const yamd_app *app, int *progress, const char **name) {
    yamd_export_job *job;
    int p;
    if (progress) *progress = 0;
    if (name) *name = NULL;
    if (!app || !app->export_job) return 0;
    job = app->export_job;
    p = app_upload_flag_val(&job->progress);
    if (p < 0) p = 0;
    if (p > 100) p = 100;
    if (progress) *progress = p;
    if (name) *name = job->name;
    return 1;
}

int yamd_app_cancel_export(yamd_app *app) {
    if (!app || !app->export_job) return 0;
    app_upload_flag_set(&app->export_job->cancel);
    return 1;
}

void yamd_app_flush_export(yamd_app *app) {
    if (!app) return;
    if (app->export_tasks) (void)yamd_task_queue_wait_idle(app->export_tasks);
    app_export_poll(app);
}

void yamd_app_set_export_gate(yamd_app *app, yamd_export_gate_fn fn, void *user) {
    if (!app) return;
    app->export_gate = fn;
    app->export_gate_user = user;
}

/* ---- in-app updates (FR-SYS-005) ---------------------------------------- */

typedef struct yamd_update_job {
    int kind; /* 0 = release check, 1 = installer download */
    int manual; /* the dialog is showing this job */
    yamd_update_net net;
    yamd_update_info info;
    char path[1024];
    volatile int cancel;
    volatile unsigned long long received;
    volatile unsigned long long total;
    int ok;
    char err[512];
} yamd_update_job;

static void app_update_store64(volatile unsigned long long *slot, unsigned long long value) {
#if defined(_WIN32)
    (void)InterlockedExchange64((volatile LONG64 *)(void *)slot, (LONG64)value);
#else
    __atomic_store_n(slot, value, __ATOMIC_RELEASE);
#endif
}

static unsigned long long app_update_load64(const volatile unsigned long long *slot) {
#if defined(_WIN32)
    return (unsigned long long)InterlockedCompareExchange64((volatile LONG64 *)(void *)slot, 0, 0);
#else
    return __atomic_load_n(slot, __ATOMIC_ACQUIRE);
#endif
}

static int app_update_progress(void *user, unsigned long long received, unsigned long long total) {
    yamd_update_job *job = (yamd_update_job *)user;
    if (job) {
        app_update_store64(&job->received, received);
        app_update_store64(&job->total, total);
    }
    return 0;
}

static int app_update_cancelled(void *user) {
    yamd_update_job *job = (yamd_update_job *)user;
    return job && app_upload_flag_val(&job->cancel);
}

static void app_update_work(void *user) {
    yamd_update_job *job = (yamd_update_job *)user;
    job->ok = 0;
    job->err[0] = '\0';
    if (job->kind == 0) {
        job->ok = yamd_update_check(&job->net, &job->info, job->err, sizeof job->err);
    } else {
        job->ok = yamd_update_download(&job->net, &job->info, job->path, app_update_progress, job,
                                       app_update_cancelled, job, job->err, sizeof job->err);
    }
}

static void app_update_ui(yamd_app *app, int state, const char *message) {
    app->shell.update_state = state;
    app->shell.update_progress = -1.0;
    snprintf(app->shell.update_message, sizeof app->shell.update_message, "%s",
             message ? message : "");
}

static int app_update_submit(yamd_app *app, yamd_update_job *job) {
    if (!app || !job) return 0;
    if (!app->update_tasks) app->update_tasks = yamd_task_queue_new();
    if (!app->update_tasks || !yamd_task_queue_submit(app->update_tasks, app_update_work, job))
        return 0;
    app->update_job = job;
    return 1;
}

/* Starts a release check in the background. A manual check opens the dialog
 * and reports its outcome there; an automatic check only opens it when a
 * newer release exists. */
static int app_update_start_check(yamd_app *app, int manual) {
    yamd_shell *sh;
    yamd_update_job *job;

    if (!app) return 0;
    sh = &app->shell;
    if (manual && app->update_installer[0] && sh->update_state == YAMD_UPDATE_UI_READY) {
        sh->update_open = true;
        return 1;
    }
    if (app->update_job) {
        if (manual) {
            sh->update_open = true;
            if (app->update_job->kind == 0) {
                app->update_job->manual = 1;
                sh->update_version[0] = '\0';
                sh->update_notes[0] = '\0';
                sh->update_can_download = 0;
                app_update_ui(app, YAMD_UPDATE_UI_CHECKING, YAMD_T("Checking for updates..."));
            }
        }
        return 1;
    }
    job = (yamd_update_job *)calloc(1, sizeof *job);
    if (!job) {
        if (manual) app_update_ui(app, YAMD_UPDATE_UI_ERROR, YAMD_T("out of memory"));
        return 0;
    }
    job->kind = 0;
    job->manual = manual ? 1 : 0;
    job->net.get = app->update_get ? app->update_get : yamd_update_get_http;
    job->net.user = app->update_get ? app->update_get_user : NULL;
    if (manual) {
        sh->update_open = true;
        sh->update_version[0] = '\0';
        sh->update_notes[0] = '\0';
        sh->update_can_download = 0;
        app_update_ui(app, YAMD_UPDATE_UI_CHECKING, YAMD_T("Checking for updates..."));
    }
    if (!app_update_submit(app, job)) {
        free(job);
        if (manual) app_update_ui(app, YAMD_UPDATE_UI_ERROR, YAMD_T("could not check for updates"));
        return 0;
    }
    return 1;
}

static int app_update_start_download(yamd_app *app) {
    yamd_shell *sh;
    yamd_update_job *job;
    char dest[1024];

    if (!app || app->update_job) return 0;
    sh = &app->shell;
    if (!sh->update_can_download || !app->update_release.has_asset) return 0;
    if (!yamd_update_download_path(app->settings_path, &app->update_release, dest, sizeof dest)) {
        app_update_ui(app, YAMD_UPDATE_UI_AVAILABLE, YAMD_T("cannot save the update"));
        return 0;
    }
    job = (yamd_update_job *)calloc(1, sizeof *job);
    if (!job) {
        app_update_ui(app, YAMD_UPDATE_UI_AVAILABLE, YAMD_T("out of memory"));
        return 0;
    }
    job->kind = 1;
    job->net.get = app->update_get ? app->update_get : yamd_update_get_http;
    job->net.user = app->update_get ? app->update_get_user : NULL;
    job->info = app->update_release;
    snprintf(job->path, sizeof job->path, "%s", dest);
    app_update_ui(app, YAMD_UPDATE_UI_DOWNLOADING, "");
    sh->update_progress = app->update_release.asset_size > 0 ? 0.0 : -1.0;
    if (!app_update_submit(app, job)) {
        free(job);
        app_update_ui(app, YAMD_UPDATE_UI_AVAILABLE, YAMD_T("cannot start the update download"));
        return 0;
    }
    return 1;
}

static void app_update_apply_result(yamd_app *app, yamd_update_job *job) {
    yamd_shell *sh;
    if (!app || !job) return;
    sh = &app->shell;
    if (job->kind == 0) {
        if (!job->ok) {
            app_update_ui(app, YAMD_UPDATE_UI_ERROR,
                          job->err[0] ? job->err : YAMD_T("could not check for updates"));
            return;
        }
        if (yamd_version_compare(job->info.version, YAMD_VERSION_STRING) <= 0) {
            if (job->manual) {
                char msg[160];
                snprintf(msg, sizeof msg, YAMD_T("YaMD %s is up to date."), YAMD_VERSION_STRING);
                app_update_ui(app, YAMD_UPDATE_UI_UP_TO_DATE, msg);
            }
            return;
        }
        app->update_release = job->info;
        snprintf(sh->update_version, sizeof sh->update_version, "%s", job->info.version);
        snprintf(sh->update_notes, sizeof sh->update_notes, "%s", job->info.notes);
        sh->update_can_download =
            (job->info.has_asset && job->info.asset_url[0] && job->info.asset_sha256[0]) ? 1 : 0;
        if (!job->info.has_asset || !job->info.asset_url[0])
            app_update_ui(app, YAMD_UPDATE_UI_AVAILABLE,
                          YAMD_T("no installer is available for this release"));
        else if (!job->info.asset_sha256[0])
            app_update_ui(app, YAMD_UPDATE_UI_AVAILABLE, YAMD_T("the update has no checksum"));
        else
            app_update_ui(app, YAMD_UPDATE_UI_AVAILABLE, "");
        /* A manual check already has its dialog open; closing it while the
         * check ran stays closed. An automatic check announces a newer release
         * once no other modal is in the way. */
        if (!job->manual) app->update_notify_pending = 1;
        return;
    }
    if (job->ok) {
        snprintf(app->update_installer, sizeof app->update_installer, "%s", job->path);
        app_update_ui(app, YAMD_UPDATE_UI_READY,
                      YAMD_T("The update has been downloaded. Restart YaMD to finish installing."));
    } else if (app_upload_flag_val(&job->cancel) || strcmp(job->err, "cancelled") == 0) {
        app_update_ui(app, YAMD_UPDATE_UI_AVAILABLE, YAMD_T("The update download was cancelled."));
    } else {
        app_update_ui(app, YAMD_UPDATE_UI_AVAILABLE,
                      job->err[0] ? job->err : YAMD_T("the update download failed"));
    }
}

/* Drains the finished update job and refreshes the dialog progress once per
 * frame. */
static void app_update_poll(yamd_app *app) {
    void *user;
    if (!app) return;
    if (app->update_job && app->update_job->kind == 1 &&
        app->shell.update_state == YAMD_UPDATE_UI_DOWNLOADING) {
        unsigned long long total = app_update_load64(&app->update_job->total);
        unsigned long long got = app_update_load64(&app->update_job->received);
        if (total == 0) total = app->update_release.asset_size;
        if (total > 0) {
            double p = (double)got / (double)total;
            if (p < 0.0) p = 0.0;
            if (p > 1.0) p = 1.0;
            app->shell.update_progress = p;
        } else {
            app->shell.update_progress = -1.0;
        }
    }
    if (app->update_tasks) {
        while (yamd_task_queue_poll(app->update_tasks, &user)) {
            yamd_update_job *job = (yamd_update_job *)user;
            if (!job) continue;
            if (job == app->update_job) {
                app->update_job = NULL;
                app_update_apply_result(app, job);
            }
            free(job);
        }
    }
    if (app->update_notify_pending && !app->shell.update_open &&
        !yamd_shell_modal_open(&app->shell)) {
        app->update_notify_pending = 0;
        app->shell.update_open = true;
    }
}

static void app_update_auto(yamd_app *app) {
    if (!app || app->update_auto_checked) return;
    app->update_auto_checked = 1;
    if (!app->settings.auto_update) return;
    if (app->update_job || app->shell.update_open) return;
    (void)app_update_start_check(app, 0);
}

/* Starts the downloaded installer: the helper outlives this process, so the
 * window saves its session and asks the event loop to quit. */
static void app_update_install(yamd_app *app) {
    char err[256];
    int ok;
    if (!app || !app->update_installer[0]) return;
    err[0] = '\0';
    if (app->update_apply)
        ok = app->update_apply(app->update_apply_user, app->update_installer, err, sizeof err);
    else
        ok = yamd_update_apply(app->update_installer, err, sizeof err);
    if (!ok) {
        app_update_ui(app, YAMD_UPDATE_UI_ERROR,
                      err[0] ? err : YAMD_T("cannot start the update installer"));
        return;
    }
    snprintf(app->message, sizeof app->message, "%s", YAMD_T("Restarting to install the update..."));
    (void)yamd_app_save_session(app);
    app->shell.update_open = false;
    app->quit = 1;
}

static void app_update_shutdown(yamd_app *app) {
    void *user;
    if (!app) return;
    if (app->update_job) app_upload_flag_set(&app->update_job->cancel);
    if (app->update_tasks) {
        (void)yamd_task_queue_wait_idle(app->update_tasks);
        while (yamd_task_queue_poll(app->update_tasks, &user))
            free((yamd_update_job *)user);
        yamd_task_queue_free(app->update_tasks);
        app->update_tasks = NULL;
    }
    app->update_job = NULL;
}

void yamd_app_set_update_net(yamd_app *app, yamd_update_get_fn fn, void *user) {
    if (!app) return;
    app->update_get = fn;
    app->update_get_user = fn ? user : NULL;
}

void yamd_app_set_update_apply(yamd_app *app, yamd_update_apply_fn fn, void *user) {
    if (!app) return;
    app->update_apply = fn;
    app->update_apply_user = fn ? user : NULL;
}

void yamd_app_flush_update(yamd_app *app) {
    if (!app) return;
    if (app->update_tasks) (void)yamd_task_queue_wait_idle(app->update_tasks);
    app_update_poll(app);
}

static int app_upload_pending_finish(yamd_app *app, int accepted) {
    int kind = app->upload_pending_kind;
    char path[1024], alt[256];
    snprintf(path, sizeof path, "%s", app->upload_pending_path);
    snprintf(alt, sizeof alt, "%s", app->upload_pending_alt);
    app->upload_pending_kind = 0;
    app->upload_pending_path[0] = '\0';
    app->upload_pending_alt[0] = '\0';
    if (kind == 0) return 0;
    if (!accepted) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Upload cancelled"));
        return 0;
    }
    app->settings.image_upload_confirmed = 1;
    if (app->settings_path[0]) (void)yamd_settings_save(&app->settings, app->settings_path);
    if (kind == 1) return yamd_app_upload_images(app);
    if (kind == 3) return app_upload_submit_one(app, 3, path, 0);
    if (kind == 2) {
        char base[1200], md_path[2048];
        yamd_settings eff;
        app_image_base_dir(&app->doc, base, sizeof base);
        app_image_settings_for_doc(app, &eff);
        if (!yamd_image_markdown_path_from(base, path, &eff, md_path, sizeof md_path))
            snprintf(md_path, sizeof md_path, "%s", path);
        if (app->upload_job) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("An upload is already running"));
            return 0;
        }
        if (!app_insert_md_image(app, alt, md_path)) return 0;
        {
            char (*paths)[1024] = (char (*)[1024])calloc(1, 1024);
            int ok;
            if (!paths) {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
                return 0;
            }
            snprintf(paths[0], 1024, "%s", path);
            ok = app_upload_submit(app, 2, paths, 1, app_active_tab_id(app));
            free(paths);
            return ok;
        }
    }
    return 0;
}

static int app_insert_prepared(yamd_app *app, const yamd_image_prepared *prep) {
    yamd_settings eff;
    app_image_settings_for_doc(app, &eff);
    if (eff.image_insert_rule == YAMD_IMAGE_UPLOAD) {
        char (*paths)[1024];
        int ok;
        if (!app_upload_configured(&app->settings)) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("No upload command configured"));
            return 0;
        }
        if (app->upload_job) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("An upload is already running"));
            return 0;
        }
        if (!app->settings.image_upload_confirmed) {
            app->upload_pending_kind = 2;
            snprintf(app->upload_pending_path, sizeof app->upload_pending_path, "%s", prep->path);
            snprintf(app->upload_pending_alt, sizeof app->upload_pending_alt, "%s", prep->alt);
            return app_open_upload_confirm(app, prep->path);
        }
        /* Insert the local reference now; the background job replaces its
         * destination with the command's address once it finishes. */
        if (!app_insert_md_image(app, prep->alt, prep->md_path)) return 0;
        paths = (char (*)[1024])calloc(1, 1024);
        if (!paths) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
            return 0;
        }
        snprintf(paths[0], 1024, "%s", prep->path);
        ok = app_upload_submit(app, 2, paths, 1, app_active_tab_id(app));
        free(paths);
        return ok;
    }
    return app_insert_md_image(app, prep->alt, prep->md_path);
}

/* The Image command's picker: starts in the document's folder (or the open
 * folder), with the configured filter. */
static int app_open_image_picker(yamd_app *app) {
    char dir[1024];
    const char *d = NULL;
    if (!app) return 0;
    if (app->doc.path && app->doc.path[0] &&
        yamd_image_path_dirname(app->doc.path, dir, sizeof dir))
        d = dir;
    else if (app->workspace.root[0])
        d = app->workspace.root;
    if (!d) d = ".";
    snprintf(app->shell.image_picker_start, sizeof app->shell.image_picker_start, "%s", d);
    app->shell.image_picker_open = true;
    return 1;
}

/* Carries out a request from the Image Operations panel: everything the panel
 * could not do itself because it edits the document, settings or starts a
 * background job. */
static int app_image_op_apply(yamd_app *app, yamd_image_op op, int rule, const char *root,
                              const char *folder, int upload_preset,
                              const char *upload_command) {
    if (!app) return 0;
    switch (op) {
    case YAMD_IMAGE_OP_INSERT:
        return app_open_image_picker(app);
    case YAMD_IMAGE_OP_SET_RULE:
        if (rule < YAMD_IMAGE_KEEP || rule > YAMD_IMAGE_UPLOAD) return 0;
        app->settings.image_insert_rule = rule;
        if (app->settings_path[0] &&
            !yamd_settings_save(&app->settings, app->settings_path)) {
            snprintf(app->message, sizeof app->message, YAMD_T("cannot write %.230s"),
                     app->settings_path);
            return 0;
        }
        snprintf(app->message, sizeof app->message, YAMD_T("Image save rule: %s"),
                 rule == YAMD_IMAGE_KEEP ? YAMD_T("keep original location")
                 : rule == YAMD_IMAGE_COPY ? YAMD_T("copy to folder")
                                           : YAMD_T("upload with command"));
        return 1;
    case YAMD_IMAGE_OP_SET_ROOT: {
        int changed;
        if (yamd_doc_readonly(&app->doc)) {
            snprintf(app->message, sizeof app->message,
                     "%s", YAMD_T("Read-only mode: this command is unavailable"));
            return 0;
        }
        changed = yamd_image_set_root_url(&app->doc, root);
        if (changed) {
            yamd_app_title(app);
            snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                     root && root[0] ? YAMD_T("Image root path set") : YAMD_T("Image root path cleared"));
            return 1;
        }
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Image root path unchanged"));
        return 0;
    }
    case YAMD_IMAGE_OP_UPLOAD_ALL:
        return yamd_app_upload_images(app);
    case YAMD_IMAGE_OP_COPY_ALL:
    case YAMD_IMAGE_OP_MOVE_ALL: {
        char base[1200], target[1200], err[256];
        yamd_settings eff;
        yamd_image_reloc_report rep;
        int move = op == YAMD_IMAGE_OP_MOVE_ALL;
        if (yamd_doc_readonly(&app->doc)) {
            snprintf(app->message, sizeof app->message,
                     "%s", YAMD_T("Read-only mode: this command is unavailable"));
            return 0;
        }
        app_image_base_dir(&app->doc, base, sizeof base);
        app_image_settings_for_doc(app, &eff);
        if (folder && folder[0]) {
            snprintf(target, sizeof target, "%s", folder);
        } else if (!yamd_image_target_folder(app->doc.path, &eff, target,
                                              sizeof target)) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("the image folder path is too long"));
            return 0;
        }
        err[0] = '\0';
        if (!yamd_image_relocate_all(&app->doc, app->doc.path, base, target, move,
                                     &eff, &rep, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                     err[0] ? err : YAMD_T("cannot move or copy the images"));
            return 0;
        }
        if (rep.copied == 0 && rep.moved == 0 && rep.downloaded == 0 && rep.rewritten == 0) {
            if (rep.failed > 0)
                snprintf(app->message, sizeof app->message,
                         "%s", YAMD_T("Some remote images could not be downloaded"));
            else if (rep.skipped > 0)
                snprintf(app->message, sizeof app->message,
                         "%s", YAMD_T("Some image files were missing; nothing changed"));
            else
                snprintf(app->message, sizeof app->message,
                         "%s", YAMD_T("All images are already in the target folder"));
            return 0;
        }
        if (rep.rewritten > 0) yamd_app_title(app);
        {
            int total = (move ? rep.moved : rep.copied) + rep.downloaded;
            snprintf(app->message, sizeof app->message, YAMD_T("%s %d image%s%s%s"),
                     move ? YAMD_T("Moved") : YAMD_T("Copied"), total, total == 1 ? "" : YAMD_T("s"),
                     rep.skipped > 0 ? YAMD_T(" (missing skipped)") : "",
                     rep.failed > 0 ? YAMD_T(" (remote downloads failed)") : "");
        }
        return rep.rewritten > 0 || rep.copied > 0 || rep.moved > 0 || rep.downloaded > 0;
    }
    case YAMD_IMAGE_OP_OPEN_UPLOAD_SETTINGS:
        app->shell.upload_settings_preset = app->settings.image_upload_preset;
        if (app->shell.upload_settings_preset < 0 ||
            app->shell.upload_settings_preset >= YAMD_UPLOAD_PRESET_COUNT)
            app->shell.upload_settings_preset = YAMD_UPLOAD_PRESET_CUSTOM;
        snprintf(app->shell.upload_settings_command,
                 sizeof app->shell.upload_settings_command, "%s",
                 app->settings.image_upload_command);
        app->shell.upload_settings_open = true;
        return 1;
    case YAMD_IMAGE_OP_SAVE_UPLOAD:
        if (!app_upload_settings_store(app, upload_preset, upload_command, 0, 1)) return 0;
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Upload settings saved"));
        return 1;
    case YAMD_IMAGE_OP_TEST_UPLOAD: {
        char test_path[1200];
        if (app->upload_job) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("An upload is already running"));
            return 0;
        }
        if (!app_upload_settings_store(app, upload_preset, upload_command, 1, 1)) return 0;
        if (!app_write_upload_test_image(app, test_path, sizeof test_path)) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("cannot write the test image"));
            return 0;
        }
        app->last_upload_url[0] = '\0';
        if (!app->settings.image_upload_confirmed) {
            app->upload_pending_kind = 3;
            do { char *dst_p = app->upload_pending_path;
                 size_t mn = strlen(test_path);
                 if (mn >= sizeof app->upload_pending_path)
                     mn = sizeof app->upload_pending_path - 1;
                 memcpy(dst_p, test_path, mn);
                 dst_p[mn] = '\0'; } while (0);
            app->upload_pending_alt[0] = '\0';
            return app_open_upload_confirm(app, test_path);
        }
        return app_upload_submit_one(app, 3, test_path, 0);
    }
    default:
        return 0;
    }
}

void yamd_app_set_clipboard_image(yamd_app *app, yamd_clipboard_image_fn fn, void *user) {
    if (!app) return;
    app->clipboard_image = fn;
    app->clipboard_image_user = fn ? user : NULL;
}

void yamd_app_set_upload_runner(yamd_app *app, yamd_upload_run_fn fn, void *user) {
    if (!app) return;
    app->upload_run = fn;
    app->upload_run_user = fn ? user : NULL;
}

void yamd_app_set_external_runner(yamd_app *app, yamd_external_run_fn fn, void *user) {
    if (!app) return;
    app->external_run = fn;
    app->external_run_user = fn ? user : NULL;
}

/* Untitled documents have no folder of their own. Copying a picture into
 * the process working directory's `assets` can fail (and would move the
 * reference whenever the app is launched from a different folder), so anchor
 * the copy beside the app's config file and use an absolute Markdown path. */
static void app_image_untitled_settings(yamd_app *app, yamd_settings *eff) {
    char dir[1024], folder[1024];
    if (!app || !eff || (app->doc.path && app->doc.path[0])) return;
    if (eff->image_insert_rule != YAMD_IMAGE_COPY) return;
    if (eff->image_folder[0] && yamd_image_path_is_absolute(eff->image_folder)) return;
    if (!app->settings_path[0] ||
        !yamd_image_path_dirname(app->settings_path, dir, sizeof dir) || !dir[0] ||
        strcmp(dir, ".") == 0)
        return;
    snprintf(folder, sizeof folder, "%.900s/%.100s", dir,
             eff->image_folder[0] ? eff->image_folder : "assets");
    if (yamd_image_path_is_absolute(folder))
        snprintf(eff->image_folder, sizeof eff->image_folder, "%s", folder);
}

int yamd_app_insert_image_file(yamd_app *app, const char *path) {
    yamd_image_prepared prep;
    yamd_settings eff;
    char base[1200], err[256];
    if (!app || !path) return 0;
    if (yamd_doc_readonly(&app->doc)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Read-only mode: this command is unavailable"));
        return 0;
    }
    app_image_base_dir(&app->doc, base, sizeof base);
    app_image_settings_for_doc(app, &eff);
    app_image_untitled_settings(app, &eff);
    err[0] = '\0';
    if (!yamd_image_prepare_with_base(app->doc.path, base, path, NULL, 0, NULL, &eff,
                                      &prep, err, sizeof err)) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                 err[0] ? err : YAMD_T("cannot insert the image"));
        return 0;
    }
    return app_insert_prepared(app, &prep);
}

int yamd_app_insert_image_bytes(yamd_app *app, const unsigned char *data, size_t len,
                                const char *name_hint) {
    yamd_image_prepared prep;
    yamd_settings eff;
    char base[1200], err[256];
    if (!app || !data || len == 0) return 0;
    if (yamd_doc_readonly(&app->doc)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Read-only mode: this command is unavailable"));
        return 0;
    }
    app_image_base_dir(&app->doc, base, sizeof base);
    app_image_settings_for_doc(app, &eff);
    app_image_untitled_settings(app, &eff);
    err[0] = '\0';
    if (!yamd_image_prepare_with_base(app->doc.path, base, NULL, data, len, name_hint,
                                      &eff, &prep, err, sizeof err)) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                 err[0] ? err : YAMD_T("cannot insert the image"));
        return 0;
    }
    return app_insert_prepared(app, &prep);
}

int yamd_app_upload_images(yamd_app *app) {
    char (*paths)[1024];
    int count = 0;
    if (!app) return 0;
    if (yamd_doc_readonly(&app->doc)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Read-only mode: this command is unavailable"));
        return 0;
    }
    if (!app_upload_configured(&app->settings)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("No upload command configured"));
        return 0;
    }
    if (app->upload_job) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("An upload is already running"));
        return 0;
    }
    paths = app_collect_upload_paths(app, &count);
    if (!paths || count == 0) {
        free(paths);
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("No local images to upload"));
        return 0;
    }
    if (!app->settings.image_upload_confirmed) {
        app->upload_pending_kind = 1;
        snprintf(app->upload_pending_path, sizeof app->upload_pending_path, "%s", paths[0]);
        app->upload_pending_alt[0] = '\0';
        free(paths);
        return app_open_upload_confirm(app, app->upload_pending_path);
    }
    {
        int ok = app_upload_submit(app, 1, paths, count, app_active_tab_id(app));
        free(paths);
        return ok;
    }
}

static int app_update_image_refs_doc(yamd_doc *doc, const char *old_path, const char *new_path) {
    yamd_image_refs refs;
    char base[1200], dest[2048];
    const char *text;
    int i, changed = 0;

    if (!doc || doc->len == 0) return 0;
    text = yamd_doc_text(doc);
    if (!text) return 0;
    app_image_base_dir(doc, base, sizeof base);
    if (!yamd_image_collect_refs(base, text, doc->len, &refs)) return 0;
    yamd_doc_begin_transaction(doc);
    for (i = refs.count - 1; i >= 0; i--) {
        const yamd_image_ref *ref = &refs.items[i];
        yamd_settings style;
        if (ref->is_remote || !ref->path[0]) continue;
        if (!yamd_image_path_equal(ref->path, old_path)) continue;
        memset(&style, 0, sizeof style);
        style.image_path_relative = !ref->absolute;
        style.image_path_dot_prefix = ref->dot_prefix;
        if (!yamd_image_markdown_path_from(base, new_path, &style, dest, sizeof dest)) continue;
        if (dest[0] == '\0') continue;
        if (yamd_doc_replace(doc, ref->start, ref->end, dest, strlen(dest))) changed = 1;
    }
    yamd_doc_end_transaction(doc);
    yamd_image_refs_free(&refs);
    return changed;
}

int yamd_app_update_image_refs(yamd_app *app, const char *old_path, const char *new_path) {
    int i, changed = 0;
    if (!app || !old_path || !new_path) return 0;
    if (app_update_image_refs_doc(&app->doc, old_path, new_path)) {
        changed = 1;
        yamd_app_title(app);
    }
    for (i = 0; i < app->tab_count; i++) {
        if (i == app->active_tab) continue;
        if (app_update_image_refs_doc(&app->tabs[i].doc, old_path, new_path)) changed = 1;
    }
    return changed;
}

/* Paste: the clipboard replaces the selection, or goes in at the caret. */
static int clipboard_paste(yamd_app *app, int plain_only) {
    const char *clip;
    size_t len = 0, n = 0;
    char *buf;

    if (!plain_only && app->clipboard_image) {
        unsigned char *img = NULL;
        size_t ilen = 0;
        char name[128];
        name[0] = '\0';
        if (app->clipboard_image(app->clipboard_image_user, &img, &ilen, name, sizeof name) &&
            img && ilen) {
            int ok;
            /* FR-WYS-024: image paste is a single-cursor path; fold first. */
            if (app->doc.cursors.count > 1) collapse_cursors_to_main(&app->doc);
            ok = yamd_app_insert_image_bytes(app, img, ilen, name[0] ? name : NULL);
            free(img);
            return ok;
        }
        free(img);
    }
    if (!app->ui) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("no window to reach the clipboard through"));
        return 0;
    }
    /* FR-CLIP-003: rich paste prefers HTML converted to Markdown in the
     * rendered view; Ctrl+Shift+V and source mode keep plain text. */
    if (!plain_only && app->shell.render) {
        const char *html = yamd_ui_clipboard_html(app->ui);
        if (html && html[0]) {
            char *md = NULL;
            size_t md_len = 0;
            if (yamd_clipboard_html_to_markdown(html, strlen(html), &md, &md_len) && md) {
                const char *plain_c = yamd_ui_clipboard(app->ui);
                int plain_ends_nl = plain_c && plain_c[0] &&
                    (plain_c[strlen(plain_c) - 1] == '\n' || plain_c[strlen(plain_c) - 1] == '\r');
                char *pbuf = NULL;
                size_t pn = 0;
                while (!plain_ends_nl && md_len > 0 &&
                       (md[md_len - 1] == '\n' || md[md_len - 1] == '\r')) md_len--;
                md[md_len] = '\0';
                if (md_len > 0) pbuf = paste_newlines(md, md_len, app->doc.eol, &pn);
                free(md);
                if (pbuf) {
                    int ok = app_paste_text(app, pbuf, pn);
                    free(pbuf);
                    if (ok) {
                        yamd_app_title(app);
                        return 1;
                    }
                }
            }
        }
    }
    clip = yamd_ui_clipboard(app->ui);
    len = clip ? strlen(clip) : 0;
    if (len == 0) return 1; /* an empty clipboard pastes nothing */
    if (!yamd_utf8_valid(clip, len)) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("the clipboard is not valid UTF-8"));
        return 0;
    }
    buf = paste_newlines(clip, len, app->doc.eol, &n);
    if (!buf) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
        return 0;
    }
    if (!app_paste_text(app, buf, n)) {
        free(buf);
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
static void emoji_refresh(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    if (sh->slash_open || sh->wiki_open) {
        sh->emoji_open = 0;
        sh->emoji_count = 0;
        return;
    }
    const char *src;
    size_t caret, a, qlen;
    int n;
    const char *names[8];
    const char *utf8s[8];
    sh->emoji_open = 0;
    sh->emoji_count = 0;
    if (app->doc.cursors.count > 1) return; /* FR-WYS-024: no emoji popup in multi-cursor mode */
    if (!app->settings.emoji_autocomplete || yamd_doc_readonly(&app->doc)) return;
    if (yamd_doc_has_selection(&app->doc)) return;
    caret = app->doc.caret;
    if (caret == 0 || caret > app->doc.len) return;
    src = yamd_doc_text(&app->doc);
    if (!src) return;
    a = caret;
    while (a > 0 && caret - a < 31) {
        unsigned char c = (unsigned char)src[a - 1];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '+' || c == '-') a--;
        else break;
    }
    if (a == 0 || src[a - 1] != ':') return;
    if (a >= 2) {
        unsigned char prev = (unsigned char)src[a - 2];
        int prev_ok = (prev == ' ' || prev == '\t' || prev == '\n' || prev == '\r' ||
                       prev == '(' || prev == '[' || prev == '{' || prev == '<' || prev == '>');
        if (!prev_ok) return;
    }
    qlen = caret - a;
    if (yamd_md_emoji_count_prefix(src + a, qlen) <= 0) return;
    n = yamd_md_emoji_prefix(src + a, qlen, 0, names, utf8s, 8);
    if (n <= 0) return;
    {
        int i;
        sh->emoji_count = n > 8 ? 8 : n;
        sh->emoji_sel = 0;
        sh->emoji_start = a - 1;
        sh->emoji_open = 1;
        for (i = 0; i < sh->emoji_count; i++) {
            snprintf(sh->emoji_names[i], sizeof sh->emoji_names[i], "%s",
                     names[i] ? names[i] : "");
            snprintf(sh->emoji_utf8[i], sizeof sh->emoji_utf8[i], "%s",
                     utf8s[i] ? utf8s[i] : "");
        }
    }
}

static int emoji_apply_selection(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    const char *u;
    size_t ulen, end;
    if (!sh->emoji_open || sh->emoji_sel < 0 || sh->emoji_sel >= sh->emoji_count) return 0;
    u = sh->emoji_utf8[sh->emoji_sel];
    ulen = strlen(u);
    end = app->doc.caret;
    if (sh->emoji_start >= end || end > app->doc.len) {
        sh->emoji_open = 0;
        sh->emoji_count = 0;
        return 1;
    }
    if (yamd_doc_replace(&app->doc, sh->emoji_start, end, u, ulen)) {
        app->doc.caret = app->doc.anchor = sh->emoji_start + ulen;
        yamd_app_title(app);
    }
    sh->emoji_open = 0;
    sh->emoji_count = 0;
    return 1;
}

/* ---- FR-MD-026: `[[` document/section picker --------------------------- */

static void app_apply_jump(yamd_app *app, size_t offset);

typedef struct wiki_hit {
    int kind; /* 0 file, 1 current-doc section, 2 other-doc section */
    int score;
    size_t seq;
    const char *label;
    const char *detail;
    const char *abs_path;
    const char *anchor_id;
    const yamd_md_anchor_entry *cur_head;
} wiki_hit;

typedef struct wiki_hits {
    wiki_hit *items;
    size_t count;
    size_t total;
    yamd_md_document *md;
    yamd_md_anchor_list anchors;
} wiki_hits;

static const char *wiki_base(const char *path) {
    const char *p, *b = path ? path : "";
    for (p = b; *p; p++) {
        if (*p == '/' || *p == '\\') b = p + 1;
    }
    return b;
}

static int wiki_cmp(const void *a, const void *b) {
    const wiki_hit *x = (const wiki_hit *)a, *y = (const wiki_hit *)b;
    if (x->score != y->score) return x->score > y->score ? -1 : 1;
    if ((x->kind == 0) != (y->kind == 0)) return x->kind == 0 ? -1 : 1;
    return x->seq < y->seq ? -1 : x->seq > y->seq ? 1 : 0;
}

static void wiki_hits_free(wiki_hits *h) {
    free(h->items);
    h->items = NULL;
    h->count = h->total = 0;
    yamd_md_anchor_list_free(&h->anchors);
    if (h->md) yamd_md_free(h->md);
    h->md = NULL;
}

static int wiki_hits_push(wiki_hits *h, const wiki_hit *hit, size_t *cap) {
    if (h->count == *cap) {
        size_t ncap = *cap ? *cap * 2 : 32;
        wiki_hit *p = (wiki_hit *)realloc(h->items, ncap * sizeof *p);
        if (!p) return 0;
        h->items = p;
        *cap = ncap;
    }
    h->items[h->count++] = *hit;
    return 1;
}

static int wiki_collect(yamd_app *app, const char *query, wiki_hits *h) {
    yamd_md_options opt;
    const char *text = yamd_doc_text(&app->doc);
    const char *cur_path = app->doc.path;
    const char *q = query ? query : "";
    int sections_only = q[0] == '#';
    size_t cap = 0, i, j, seq = 0;
    if (sections_only) q++;
    memset(h, 0, sizeof *h);
    yamd_md_options_typora(&opt);
    opt.defer_inlines = 0;
    h->md = yamd_md_parse(text, app->doc.len, &opt);
    if (h->md) (void)yamd_md_heading_anchors_build(h->md, text, app->doc.len, &h->anchors);
    if (!sections_only && app->wiki_index && app->wiki_index->cur) {
        const yamd_wiki_snapshot *snap = app->wiki_index->cur;
        for (i = 0; i < snap->doc_count; i++) {
            const yamd_wiki_doc_entry *d = &snap->docs[i];
            wiki_hit hit;
            int s1, s2, s;
            if (cur_path && yamd_path_same_file_utf8(cur_path, d->abs_path)) continue;
            s1 = yamd_wiki_score(q, d->name_no_ext, NULL);
            {
                const char *base = wiki_base(d->abs_path);
                s2 = yamd_wiki_score(q, d->name_no_ext, base);
                s = s1 > s2 ? s1 : s2;
                s1 = yamd_wiki_score(q, d->name_no_ext, d->rel_path);
                if (s1 > s) s = s1;
            }
            if (s < 0) continue;
            memset(&hit, 0, sizeof hit);
            hit.kind = 0; hit.score = s; hit.seq = seq++;
            hit.label = d->name_no_ext; hit.detail = d->rel_path; hit.abs_path = d->abs_path;
            h->total++;
            if (h->count < 200 && !wiki_hits_push(h, &hit, &cap)) goto fail;
        }
    }
    for (i = 0; i < h->anchors.count; i++) {
        const yamd_md_anchor_entry *e = &h->anchors.items[i];
        int s = sections_only ? yamd_wiki_score(q, e->title, NULL)
                              : yamd_wiki_score(q, e->title, cur_path ? wiki_base(cur_path) : NULL);
        wiki_hit hit;
        if (s < 0) continue;
        memset(&hit, 0, sizeof hit);
        hit.kind = 1; hit.score = s; hit.seq = seq++;
        hit.label = e->title; hit.detail = cur_path ? wiki_base(cur_path) : YAMD_T("Untitled");
        hit.abs_path = cur_path ? cur_path : ""; hit.anchor_id = e->anchor_id; hit.cur_head = e;
        h->total++;
        if (h->count < 200 && !wiki_hits_push(h, &hit, &cap)) goto fail;
    }
    if (!sections_only && app->wiki_index && app->wiki_index->cur) {
        const yamd_wiki_snapshot *snap = app->wiki_index->cur;
        for (i = 0; i < snap->doc_count; i++) {
            const yamd_wiki_doc_entry *d = &snap->docs[i];
            if (cur_path && yamd_path_same_file_utf8(cur_path, d->abs_path)) continue;
            for (j = 0; j < d->head_count; j++) {
                const yamd_wiki_heading_entry *e = &d->heads[j];
                int s = yamd_wiki_score(q, e->title, d->name_no_ext);
                wiki_hit hit;
                if (s < 0) continue;
                memset(&hit, 0, sizeof hit);
                hit.kind = 2; hit.score = s; hit.seq = seq++;
                hit.label = e->title; hit.detail = d->rel_path ? d->rel_path : d->name_no_ext;
                hit.abs_path = d->abs_path; hit.anchor_id = e->anchor_id;
                h->total++;
                if (h->count < 200 && !wiki_hits_push(h, &hit, &cap)) goto fail;
            }
        }
    }
    if (h->count > 1) qsort(h->items, h->count, sizeof *h->items, wiki_cmp);
    return 1;
fail:
    wiki_hits_free(h);
    return 0;
}

static void wiki_copy_utf8(char *dst, size_t cap, const char *src) {
    size_t n;
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int app_wiki_probe_ok(const yamd_app *app, size_t trigger) {
    const char *s = yamd_doc_text(&app->doc);
    size_t caret = app->doc.caret;
    size_t ls = trigger, le, i, ticks = 0, dollars = 0;
    int fences = 0;
    if (trigger + 2 > app->doc.len || s[trigger] != '[' || s[trigger + 1] != '[') return 0;
    /* Escaped opening bracket: odd backslashes before the first `[`. */
    while (trigger > 0 && s[trigger - 1] == '\\') { trigger--; ticks++; }
    if (ticks & 1) return 0;
    trigger = app->doc.caret >= 2 ? app->doc.caret - 2 : 0;
    if (s[trigger] != '[' || s[trigger + 1] != '[') return 0;
    while (ls > 0 && s[ls - 1] != '\n') ls--;
    le = ls;
    while (le < app->doc.len && s[le] != '\n') le++;
    /* Pipe table row. */
    for (i = ls; i < le && (s[i] == ' ' || s[i] == '\t'); i++) {}
    if (i < le && s[i] == '|') return 0;
    /* Fenced code parity before this line. */
    for (i = 0; i < ls; i++) {
        if (i == 0 || s[i - 1] == '\n') {
            size_t k = i;
            while (k < ls && (s[k] == ' ' || s[k] == '\t')) k++;
            if (k + 2 < app->doc.len && ((s[k] == '`' && s[k + 1] == '`' && s[k + 2] == '`') ||
                                         (s[k] == '~' && s[k + 1] == '~' && s[k + 2] == '~')))
                fences++;
        }
    }
    if (fences & 1) return 0;
    /* Front matter. */
    if (app->doc.len >= 4 && s[0] == '-' && s[1] == '-' && s[2] == '-' &&
        (s[3] == '\n' || s[3] == '\r')) {
        size_t close = 4, close_at = (size_t)-1;
        while (close + 3 <= app->doc.len) {
            if (s[close] == '-' && s[close + 1] == '-' && s[close + 2] == '-' &&
                (close + 3 == app->doc.len || s[close + 3] == '\n' || s[close + 3] == '\r')) {
                close_at = close;
                break;
            }
            close++;
        }
        if (close_at == (size_t)-1 || caret < close_at) return 0;
    }
    /* Inline code / inline math parity on this line before the trigger. */
    for (i = ls; i < trigger; i++) {
        if (s[i] == '`') ticks++;
        if (s[i] == '$' && (i == 0 || s[i - 1] != '\\')) dollars++;
    }
    if (ticks & 1) return 0;
    if (dollars & 1) return 0;
    /* Inline link destination/label: inside `[...](...)` on this line. */
    {
        size_t lb = (size_t)-1, rb = (size_t)-1, rp = (size_t)-1;
        for (i = ls; i < trigger; i++) {
            if (s[i] == '[') lb = i;
            else if (s[i] == ']') { rb = i; }
            else if (s[i] == ')' && rb != (size_t)-1) rp = i;
        }
        if (lb != (size_t)-1 && rb != (size_t)-1 && rp == (size_t)-1 && trigger > lb) return 0;
    }
    return 1;
}

static void app_wiki_view_refresh(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    wiki_hits h;
    size_t i, start;
    int shown;
    yamd_shell *s = sh;
    if (!sh->wiki_open) return;
    if (!wiki_collect(app, sh->wiki_query, &h)) return;
    sh->wiki_match_count = (int)h.count;
    if (sh->wiki_match_count <= 0) sh->wiki_selected = 0;
    else if (sh->wiki_selected < 0) sh->wiki_selected = 0;
    else if (sh->wiki_selected >= sh->wiki_match_count)
        sh->wiki_selected = sh->wiki_match_count - 1;
    for (i = 0; i < 200; i++) sh->wiki_match_indices[i] = (int)i;
    start = sh->wiki_selected >= 12 ? (size_t)(sh->wiki_selected - 11) : 0;
    sh->wiki_window_start = (int)start;
    shown = sh->wiki_match_count - (int)start;
    if (shown > 12) shown = 12;
    if (shown < 0) shown = 0;
    for (i = 0; i < 12; i++) { s->wiki_label[i][0] = '\0'; s->wiki_detail[i][0] = '\0'; s->wiki_is_section[i] = 0; }
    for (i = 0; i < (size_t)shown && start + i < h.count && i < 12; i++) {
        const wiki_hit *hit = &h.items[start + i];
        const char *lbl = hit->label && hit->label[0] ? hit->label : (hit->kind == 0 ? wiki_base(hit->abs_path) : "(?)");
        wiki_copy_utf8(s->wiki_label[i], sizeof s->wiki_label[i], lbl);
        if (hit->kind == 0) wiki_copy_utf8(s->wiki_detail[i], sizeof s->wiki_detail[i], hit->detail);
        else {
            char detail[260];
            /* Other document section: `<document> › <section>`; active one:
             * just "Current document". */
            if (hit->kind == 1) snprintf(detail, sizeof detail, "%s", YAMD_T("Current document"));
            else snprintf(detail, sizeof detail, "%s › %s", hit->detail ? hit->detail : "", hit->label ? hit->label : "");
            wiki_copy_utf8(s->wiki_detail[i], sizeof s->wiki_detail[i], detail);
        }
        s->wiki_is_section[i] = hit->kind != 0;
    }
    wiki_hits_free(&h);
}

static void app_wiki_close(yamd_app *app, int dismissed) {
    yamd_shell *sh = &app->shell;
    if (dismissed && sh->wiki_open) {
        app->wiki_dismissed = 1;
        app->wiki_dismissed_start = sh->wiki_trigger_start;
    }
    sh->wiki_open = 0;
    sh->wiki_match_count = 0;
    sh->wiki_selected = 0;
    sh->wiki_query[0] = '\0';
}

static void app_wiki_refresh(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    const char *s = yamd_doc_text(&app->doc);
    if (app->wiki_dismissed) {
        if (app->wiki_dismissed_start + 2 > app->doc.len ||
            s[app->wiki_dismissed_start] != '[' || s[app->wiki_dismissed_start + 1] != '[')
            app->wiki_dismissed = 0;
    }
    if (sh->wiki_open) {
        size_t qlen;
        int ok = 1;
        if (app->doc.cursors.count > 1 || yamd_doc_readonly(&app->doc) ||
            app->doc.caret < sh->wiki_query_start || sh->wiki_trigger_start + 2 > app->doc.len ||
            sh->wiki_query_start < sh->wiki_trigger_start + 2 ||
            s[sh->wiki_trigger_start] != '[' || s[sh->wiki_trigger_start + 1] != '[')
            ok = 0;
        qlen = ok ? app->doc.caret - sh->wiki_query_start : 0;
        if (ok) {
            size_t i;
            if (qlen > 64) ok = 0;
            for (i = 0; i < qlen && ok; i++) {
                char c = s[sh->wiki_query_start + i];
                if (c == '\n' || c == '\r' || c == ']') ok = 0;
            }
        }
        if (!ok) { app_wiki_close(app, 0); return; }
        memcpy(sh->wiki_query, s + sh->wiki_query_start, qlen);
        sh->wiki_query[qlen] = '\0';
        app_wiki_view_refresh(app);
        return;
    }
    if (app->doc.cursors.count > 1 || yamd_doc_readonly(&app->doc) ||
        yamd_shell_modal_open(sh) || sh->emoji_open || sh->slash_open ||
        app->doc.caret < 2 || app->doc.caret != app->doc.anchor)
        return;
    if (app->wiki_dismissed) return;
    if (!app_wiki_probe_ok(app, app->doc.caret - 2)) return;
    sh->wiki_open = 1;
    sh->wiki_trigger_start = app->doc.caret - 2;
    sh->wiki_query_start = app->doc.caret;
    sh->wiki_selected = 0;
    sh->wiki_query[0] = '\0';
    sh->wiki_chosen = -1;
    app_wiki_view_refresh(app);
}

static void app_wiki_after_edit(yamd_app *app) { app_wiki_refresh(app); }

static int app_wiki_commit_index(yamd_app *app, int abs_index) {
    yamd_shell *sh = &app->shell;
    wiki_hits h;
    const wiki_hit *hit;
    char *link = NULL, *rel = NULL, *enc = NULL, *dir = NULL;
    size_t end, link_len;
    int ok = 0;
    if (!wiki_collect(app, sh->wiki_query, &h)) { app_wiki_close(app, 0); return 0; }
    if (abs_index < 0 || (size_t)abs_index >= h.count) {
        wiki_hits_free(&h);
        app_wiki_close(app, 0);
        return 1;
    }
    hit = &h.items[abs_index];
    if (!app->doc.path || !app->doc.path[0]) {
        wiki_hits_free(&h);
        app_wiki_close(app, 0);
        (void)yamd_app_command(app, YAMD_CMD_SAVE);
        snprintf(app->message, sizeof app->message, "%s",
                 YAMD_T("Save the document first to insert a link"));
        return 1;
    }
    if (hit->kind == 0) {
        dir = yamd_path_dirname_utf8(app->doc.path);
        rel = dir && hit->abs_path ? yamd_path_relative_to_utf8(dir, hit->abs_path) : NULL;
        enc = rel ? yamd_md_link_encode_dest_path(rel) : NULL;
        link = enc ? yamd_md_link_format(hit->label, enc, NULL) : NULL;
    } else if (hit->kind == 1) {
        link = hit->anchor_id ? yamd_md_link_format(hit->label, "", hit->anchor_id) : NULL;
    } else {
        dir = yamd_path_dirname_utf8(app->doc.path);
        rel = dir && hit->abs_path ? yamd_path_relative_to_utf8(dir, hit->abs_path) : NULL;
        enc = rel ? yamd_md_link_encode_dest_path(rel) : NULL;
        link = enc ? yamd_md_link_format(hit->label, enc, hit->anchor_id) : NULL;
    }
    if (!link) goto done;
    end = app->doc.caret;
    {
        const char *s = yamd_doc_text(&app->doc);
        int n = 0;
        while (n < 2 && end < app->doc.len && s[end] == ']') { end++; n++; }
    }
    link_len = strlen(link);
    if (yamd_doc_replace(&app->doc, sh->wiki_trigger_start, end, link, link_len)) {
        app_wiki_close(app, 0);
        app->doc.caret = sh->wiki_trigger_start + link_len;
        app->doc.anchor = app->doc.caret;
        yamd_app_title(app);
        app_apply_jump(app, app->doc.caret);
        app->shell.canvas_focus_pending = 1;
        ok = 1;
    }
done:
    free(link); free(rel); free(enc); free(dir);
    wiki_hits_free(&h);
    return ok;
}

static int app_wiki_commit_selected(yamd_app *app) {
    return app_wiki_commit_index(app, app->shell.wiki_selected);
}

/* ---- FR-CMD-006: slash-menu session, filtering and commit -------------- */

static int app_slash_match_context(yamd_app *app, yamd_slash_trigger *trig) {
    const char *text = yamd_doc_text(&app->doc);
    yamd_md_options opt;
    yamd_md_document *md;
    int type = -1, i, n;
    if (!text || !trig) return 0;
    yamd_md_options_typora(&opt);
    md = yamd_md_parse(text, app->doc.len, &opt);
    if (md) {
        n = yamd_md_block_count(md);
        for (i = 0; i < n; i++) {
            size_t bs = 0, be = 0;
            yamd_md_node *b = yamd_md_block_at(md, i, &bs, &be);
            if (b && app->doc.caret >= bs && app->doc.caret <= be) {
                type = (int)b->type;
                break;
            }
        }
        yamd_md_free(md);
    }
    return yamd_slash_trigger_check(text, app->doc.len, app->doc.caret, type, trig);
}

static void app_slash_close(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    sh->slash_open = 0;
    sh->slash_selected = 0;
    sh->slash_match_count = 0;
    sh->slash_commit_index = -1;
    sh->slash_visible_count = 0;
}

static void app_slash_update_matches(yamd_app *app, const yamd_slash_trigger *trig) {
    yamd_shell *sh = &app->shell;
    char q[YAMD_SLASH_QUERY_MAX + 1];
    size_t qlen, total;
    if (!trig || trig->query_end < trig->query_start ||
        trig->query_end - trig->query_start > YAMD_SLASH_QUERY_MAX) {
        app_slash_close(app);
        return;
    }
    qlen = trig->query_end - trig->query_start;
    memcpy(q, yamd_doc_text(&app->doc) + trig->query_start, qlen);
    q[qlen] = '\0';
    total = yamd_slash_filter(q, sh->slash_match_indices, 64);
    sh->slash_match_count = (int)total;
    if (sh->slash_match_count <= 0) sh->slash_selected = 0;
    else if (sh->slash_selected < 0) sh->slash_selected = 0;
    else if (sh->slash_selected >= sh->slash_match_count)
        sh->slash_selected = sh->slash_match_count - 1;
}

static void app_slash_revalidate(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    yamd_slash_trigger trig;
    unsigned id;
    if (!sh->slash_open) return;
    id = (app->active_tab >= 0 && app->active_tab < app->tab_count)
             ? app->tabs[app->active_tab].id : 0u;
    if (app->active_tab != app->slash_session_tab || id != app->slash_session_id ||
        yamd_shell_modal_open(sh) || yamd_doc_readonly(&app->doc) ||
        app->doc.cursors.count > 1 || app->doc.caret != app->doc.anchor) {
        app_slash_close(app);
        return;
    }
    if (!app_slash_match_context(app, &trig) || trig.slash_start != app->slash_session_slash) {
        app_slash_close(app);
        return;
    }
    app_slash_update_matches(app, &trig);
}

static void app_slash_after_text(yamd_app *app, const char *text, size_t len) {
    yamd_shell *sh = &app->shell;
    yamd_slash_trigger trig;
    if (len != 1 || text[0] != '/' || sh->slash_open || sh->wiki_open) return;
    if (yamd_doc_readonly(&app->doc) || app->doc.cursors.count > 1 ||
        app->doc.caret != app->doc.anchor || yamd_shell_modal_open(sh))
        return;
    if (!app_slash_match_context(app, &trig)) return;
    sh->slash_open = 1;
    sh->slash_selected = 0;
    sh->slash_commit_index = -1;
    app->slash_session_tab = app->active_tab;
    app->slash_session_id = (app->active_tab >= 0 && app->active_tab < app->tab_count)
                               ? app->tabs[app->active_tab].id : 0u;
    app->slash_session_slash = trig.slash_start;
    sh->emoji_open = 0;
    sh->emoji_count = 0;
    app_slash_update_matches(app, &trig);
}

static int app_slash_commit(yamd_app *app, int match_rank) {
    yamd_shell *sh = &app->shell;
    yamd_slash_trigger trig;
    const yamd_slash_item *cat;
    char q[YAMD_SLASH_QUERY_MAX + 1], *rep;
    size_t qlen, rep_len = 0, caret_rel = 0, landing;
    int indices[64], total, dir, ok;
    if (!sh->slash_open || match_rank < 0) return 0;
    if (!app_slash_match_context(app, &trig) ||
        trig.slash_start != app->slash_session_slash ||
        trig.query_end < trig.query_start ||
        trig.query_end - trig.query_start > YAMD_SLASH_QUERY_MAX) {
        app_slash_close(app);
        return 0;
    }
    qlen = trig.query_end - trig.query_start;
    memcpy(q, yamd_doc_text(&app->doc) + trig.query_start, qlen);
    q[qlen] = '\0';
    total = (int)yamd_slash_filter(q, indices, 64);
    if (match_rank >= total) { app_slash_close(app); return 0; }
    cat = yamd_slash_catalog(NULL);
    dir = indices[match_rank];
    if (dir < 0 || dir >= (int)YAMD_SLASH_KIND_COUNT) { app_slash_close(app); return 0; }
    rep = yamd_slash_build_replacement(yamd_doc_text(&app->doc), app->doc.len,
                                       app->doc.eol, trig.line_start, trig.line_end_full,
                                       cat[dir].kind, &rep_len, &caret_rel);
    if (!rep) { app_slash_close(app); return 0; }
    app_slash_close(app);
    landing = trig.line_start + caret_rel;
    yamd_doc_begin_transaction(&app->doc);
    ok = yamd_doc_replace(&app->doc, trig.line_start, trig.line_end_full, rep, rep_len);
    if (ok) app->doc.caret = app->doc.anchor = landing;
    yamd_doc_end_transaction(&app->doc);
    free(rep);
    if (!ok) return 0;
    yamd_app_title(app);
    app_apply_jump(app, landing);
    app->shell.canvas_focus_pending = 1;
    return 1;
}

static int route_input(void *user, const yamd_ui_event *ev) {
    yamd_app *app = (yamd_app *)user;
    /* Keep the parse current between queued events, not only between frames. */
    if (app->shell.render) (void)yamd_doc_view_sync(&app->shell.view, &app->doc);
    switch (ev->kind) {
    case YAMD_UI_EVENT_KEY: {
        /* Read-only mode keeps navigation and selection; every key that could
         * edit text is consumed without doing anything (FR-WYS-019). */
        if (yamd_doc_readonly(&app->doc)) {
            int nav = ev->key == YAMD_UI_KEY_LEFT || ev->key == YAMD_UI_KEY_RIGHT ||
                      ev->key == YAMD_UI_KEY_UP || ev->key == YAMD_UI_KEY_DOWN ||
                      ev->key == YAMD_UI_KEY_HOME || ev->key == YAMD_UI_KEY_END ||
                      ev->key == YAMD_UI_KEY_PAGE_UP || ev->key == YAMD_UI_KEY_PAGE_DOWN ||
                      (ev->ctrl && !ev->alt && ev->key == YAMD_UI_KEY_A);
            if (ev->key == YAMD_UI_KEY_TAB) return 0; /* focus navigation */
            if (!nav) return 1;
        }
        /* FR-WYS-024 (plan D7): with several cursors the keys below operate
         * on every cursor. Any other key falls through to the single-cursor
         * path after folding the set to its primary. */
        if (app->doc.cursors.count > 1) {
            if (!ev->ctrl && !ev->alt) {
                if (ev->key == YAMD_UI_KEY_ESCAPE) {
                    collapse_cursors_to_main(&app->doc);
                    app->doc.pending_bold = 0;
                    app->shell.emoji_open = 0;
                    app->shell.emoji_count = 0;
                    return 1;
                }
                if (ev->key == YAMD_UI_KEY_BACKSPACE || ev->key == YAMD_UI_KEY_DELETE) {
                    app->doc.pending_bold = 0;
                    (void)app_mc_delete(app, ev->key == YAMD_UI_KEY_BACKSPACE);
                    return 1;
                }
                if (ev->key == YAMD_UI_KEY_ENTER) {
                    size_t eol_len = 1;
                    const char *eol = doc_eol_str(&app->doc, &eol_len);
                    (void)app_mc_insert_text(app, eol, eol_len);
                    return 1;
                }
                if (ev->key == YAMD_UI_KEY_LEFT || ev->key == YAMD_UI_KEY_RIGHT ||
                    ev->key == YAMD_UI_KEY_UP || ev->key == YAMD_UI_KEY_DOWN ||
                    ev->key == YAMD_UI_KEY_HOME || ev->key == YAMD_UI_KEY_END) {
                    (void)app_mc_move(app, ev->key, ev->shift != 0);
                    return 1;
                }
            }
            collapse_cursors_to_main(&app->doc);
        }
        if (app->shell.slash_open) {
            yamd_shell *sh = &app->shell;
            if (ev->key == YAMD_UI_KEY_ESCAPE) {
                app_slash_close(app);
                sh->canvas_focus_pending = 1;
                return 1;
            }
            if (!ev->ctrl && !ev->alt && sh->slash_match_count > 0 &&
                (ev->key == YAMD_UI_KEY_UP || ev->key == YAMD_UI_KEY_DOWN)) {
                int cnt = sh->slash_match_count;
                if (ev->key == YAMD_UI_KEY_UP)
                    sh->slash_selected = sh->slash_selected == 0 ? cnt - 1 : sh->slash_selected - 1;
                else
                    sh->slash_selected = (sh->slash_selected + 1) % cnt;
                return 1;
            }
            if (!ev->ctrl && !ev->alt && !ev->shift && ev->key == YAMD_UI_KEY_ENTER) {
                if (sh->slash_match_count > 0) {
                    (void)app_slash_commit(app, sh->slash_selected);
                    return 1;
                }
                app_slash_close(app);
            } else if (!ev->ctrl && !ev->alt && ev->key == YAMD_UI_KEY_TAB) {
                app_slash_close(app);
                return 0;
            }
            /* Backspace and other keys fall through to normal editing; the
             * frame/secondary revalidation closes or refreshes the menu. */
        }
        if (app->shell.emoji_open) {
            if (ev->key == YAMD_UI_KEY_ESCAPE) {
                app->shell.emoji_open = 0;
                app->shell.emoji_count = 0;
                return 1;
            }
            if (!ev->ctrl && !ev->alt && app->shell.emoji_count > 0 &&
                (ev->key == YAMD_UI_KEY_UP || ev->key == YAMD_UI_KEY_DOWN)) {
                int cnt = app->shell.emoji_count;
                int d = ev->key == YAMD_UI_KEY_DOWN ? 1 : cnt - 1;
                app->shell.emoji_sel = (app->shell.emoji_sel + d) % cnt;
                return 1;
            }
            if (!ev->ctrl && !ev->alt &&
                (ev->key == YAMD_UI_KEY_ENTER || ev->key == YAMD_UI_KEY_TAB))
                return emoji_apply_selection(app);
            if (ev->key != YAMD_UI_KEY_BACKSPACE) app->shell.emoji_open = 0;
        }
        if (app->shell.wiki_open) {
            if (ev->key == YAMD_UI_KEY_ESCAPE) {
                app_wiki_close(app, 1);
                app->shell.canvas_focus_pending = 1;
                return 1;
            }
            if (!ev->ctrl && !ev->alt && ev->key == YAMD_UI_KEY_UP) {
                int cnt = app->shell.wiki_match_count;
                if (cnt > 0) app->shell.wiki_selected = (app->shell.wiki_selected + cnt - 1) % cnt;
                app_wiki_view_refresh(app);
                return 1;
            }
            if (!ev->ctrl && !ev->alt && ev->key == YAMD_UI_KEY_DOWN) {
                int cnt = app->shell.wiki_match_count;
                if (cnt > 0) app->shell.wiki_selected = (app->shell.wiki_selected + 1) % cnt;
                app_wiki_view_refresh(app);
                return 1;
            }
            if (!ev->ctrl && !ev->alt && !ev->shift && ev->key == YAMD_UI_KEY_ENTER) {
                if (app->shell.wiki_match_count > 0) {
                    (void)app_wiki_commit_selected(app);
                    return 1;
                }
                app_wiki_close(app, 0);
            }
            if (!ev->ctrl && !ev->alt && ev->key == YAMD_UI_KEY_TAB) {
                app_wiki_close(app, 0);
                return 0;
            }
        }

        /* Shift turns every movement into an extension of the selection: the
         * caret moves, the anchor stays. The movement functions below move the
         * caret (and by default drop the selection), so the anchor is saved
         * here and put back when the key was a shifted one. */
        int extend = ev->shift != 0;
        size_t anchor = app->doc.anchor;
        int handled = 1, is_move = 1;

        if (app->doc.pending_bold) {
            if (ev->key == YAMD_UI_KEY_BACKSPACE) {
                app->doc.pending_bold = 0;
                return 1; /* Backspace exits bold input without eating prior text */
            }
            switch (ev->key) {
            case YAMD_UI_KEY_UP: case YAMD_UI_KEY_DOWN:
            case YAMD_UI_KEY_LEFT: case YAMD_UI_KEY_RIGHT:
            case YAMD_UI_KEY_HOME: case YAMD_UI_KEY_END:
            case YAMD_UI_KEY_PAGE_UP: case YAMD_UI_KEY_PAGE_DOWN:
            case YAMD_UI_KEY_TAB: case YAMD_UI_KEY_ENTER: case YAMD_UI_KEY_DELETE:
                app->doc.pending_bold = 0;
                break;
            default:
                if (ev->ctrl || ev->alt) app->doc.pending_bold = 0;
                break;
            }
        }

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
                size_t start_at = 0;
                app->doc.caret = to_end ? app->doc.len : 0;
                if (!to_end && app->shell.render &&
                    yamd_doc_view_start_offset(&app->shell.view, &start_at))
                    app->doc.caret = start_at;
                if (app->shell.render) yamd_doc_view_reveal(&app->shell.view);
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
                if (yamd_doc_view_page(&app->shell.view, app->doc.caret, dir, &at) == 0) {
                    app->doc.caret = at;
                    yamd_doc_view_reveal(&app->shell.view);
                } else {
                    yamd_doc_view_reveal(&app->shell.view);
                }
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
                    /* Walking cells moves the caret without editing the
                     * document, so the old selection anchor has to be dropped
                     * here as well: left behind, the next keystroke replaces
                     * the bytes between the previous cell and the new one and
                     * deletes the pipe that closes the cell. */
                    app->doc.caret = app->doc.anchor = at;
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
        if (ev->key == YAMD_UI_KEY_BACKSPACE) { emoji_refresh(app); app_wiki_after_edit(app); app_slash_revalidate(app); }
        return handled;
    }
    case YAMD_UI_EVENT_TEXT:
        if (yamd_doc_readonly(&app->doc)) return 1;
        /* FR-WYS-024: committed text (typed chars, IME commit) goes to every
         * cursor in one batch; smart punctuation and auto-pair stay single. */
        if (app->doc.cursors.count > 1) {
            app->doc.pending_bold = 0;
            app->shell.emoji_open = 0;
            app->shell.emoji_count = 0;
            (void)app_mc_insert_text(app, ev->text, ev->text_len);
            return 1;
        }
        if (app->shell.slash_open) {
            app->doc.pending_bold = 0;
            if (yamd_editor_text(&app->doc, ev->text, ev->text_len))
                yamd_app_title(app);
            app_slash_revalidate(app);
            return 1;
        }
        if (app->shell.wiki_open) {
            app->doc.pending_bold = 0;
            if (yamd_editor_text(&app->doc, ev->text, ev->text_len)) {
                yamd_app_title(app);
                app_wiki_refresh(app);
            }
            return 1;
        }
        if (app->doc.pending_bold) {
            if (yamd_format_insert_text(&app->doc, ev->text, ev->text_len)) {
                yamd_app_title(app);
                emoji_refresh(app);
                app_wiki_after_edit(app);
            }
            return 1;
        }
        if (app->shell.render && (app->settings.smart_quotes || app->settings.smart_dashes)) {
            int smart_flags = 0;
            if (app->settings.smart_quotes) smart_flags |= YAMD_SMART_QUOTES;
            if (app->settings.smart_dashes) smart_flags |= YAMD_SMART_DASHES | YAMD_SMART_ELLIPSIS;
            if (yamd_edit_smart_punct_md(&app->doc, ev->text, ev->text_len, smart_flags,
                                         app->settings.auto_pair_brackets, rendered_md(app))) {
                yamd_app_title(app);
                emoji_refresh(app);
                app_wiki_after_edit(app);
                return 1;
            }
        }
        if (yamd_edit_auto_pair(&app->doc, ev->text, ev->text_len,
                                app->settings.auto_pair_brackets,
                                app->settings.auto_pair_markdown)) {
            yamd_app_title(app);
            emoji_refresh(app);
            app_wiki_after_edit(app);
            return 1;
        }
        if (yamd_editor_text(&app->doc, ev->text, ev->text_len)) {
            yamd_app_title(app);
            emoji_refresh(app);
            app_wiki_after_edit(app);
            app_slash_after_text(app, ev->text, ev->text_len);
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

/* Checks every open file against the identity recorded at open/save. With no
 * unsaved edits an external change reloads immediately and leaves a status
 * notice; with unsaved edits nothing is changed here, because the conflict is
 * resolved in front of the next save (docs/03 §3.9.10). */
static void app_poll_external(yamd_app *app) {
    double now;
    int i, reloaded = 0;

    if (!app) return;
    app_active_to_slot(app);
    now = yamd_clock_now();
    for (i = 0; i < app->tab_count; i++) {
        yamd_app_tab *t = &app->tabs[i];
        yamd_doc *doc = app_tab_doc(app, i);
        int changed = 0;
        char err[256];
        char base[256];

        if (!doc || !doc->path || !doc->identity.valid) continue;
        if (!t->external_check_armed) {
            t->external_check_at = now + 2.0;
            t->external_check_armed = 1;
            continue;
        }
        if (now < t->external_check_at) continue;
        t->external_check_at = now + 2.0;
        if (yamd_file_check_external(doc, &changed) != 0 || !changed) continue;
        if (doc->modified) continue;
        if (!yamd_file_reload(doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, YAMD_T("cannot reload %.200s: %s"),
                     yamd_file_base_name(doc->path), err);
            yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
            continue;
        }
        if (t->snapshot_active && app->recovery_dir[0])
            app_snapshot_remove(app, app->recovery_dir, t->recovery_key);
        t->snapshot_active = 0;
        t->snapshot_armed = 0;
        t->autosave_armed = 0;
        t->recovered = 0;
        snprintf(base, sizeof base, "%.200s", yamd_file_base_name(doc->path));
        snprintf(app->message, sizeof app->message, YAMD_T("File changed on disk; reloaded %s"), base);
        yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
        reloaded = 1;
    }
    app_slot_to_active(app);
    if (reloaded) yamd_app_title(app);
}

/* One shared timer tick for the two period jobs of docs/03 §3.9.9: recovery
 * snapshots every 10 seconds for any unsaved document (immediately on the first
 * dirty frame, so a kill right after an edit still recovers it), and optional
 * timed autosave at settings.auto_save_interval seconds. Both use the same
 * injectable clock and the same due check; every tab has its own schedule. */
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

/* Schedules a snapshot on the background writer (NFR-PERF-034): the frame
 * only serializes the bytes; the worker creates the directory, writes the temp
 * file, flushes it and replaces the snapshot. Without a writer thread the old
 * synchronous write is the fallback. */
static int app_snapshot_submit(yamd_app *app, yamd_doc *doc, double now, char *err,
                               size_t err_cap) {
    unsigned char *data = NULL;
    size_t len = 0;
    char file[1200];

    if (!app->recovery_dir[0]) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("no recovery directory"));
        return 0;
    }
    if (!yamd_recovery_serialize(doc, now, &data, &len, err, err_cap)) return 0;
    if (!yamd_recovery_file_path(app->recovery_dir, doc->path ? doc->path : "", file,
                                 sizeof file)) {
        free(data);
        if (err) snprintf(err, err_cap, "%s", YAMD_T("recovery path is too long"));
        return 0;
    }
    if (!app->recovery_writer) app->recovery_writer = yamd_recovery_writer_new();
    if (!app->recovery_writer) {
        free(data);
        return yamd_recovery_write(app->recovery_dir, doc, now, err, err_cap);
    }
    if (!yamd_recovery_writer_submit(app->recovery_writer, file, data, len, err, err_cap)) {
        free(data);
        return 0;
    }
    return 1;
}

static void app_file_timers(yamd_app *app) {
    double now = yamd_clock_now();
    char err[256];
    int i, saved = 0;

    app_active_to_slot(app);
    for (i = 0; i < app->tab_count; i++) {
        yamd_app_tab *t = &app->tabs[i];
        yamd_doc *doc = app_tab_doc(app, i);

        if (!doc) continue;
        /* Recovery snapshot: always on while the document has unsaved changes. */
        if (doc->modified && app->recovery_dir[0]) {
            if (!t->snapshot_armed) {
                t->snapshot_armed = 1;
                t->snapshot_next_at = now;
            }
            if (now >= t->snapshot_next_at) {
                if (app_snapshot_submit(app, doc, now, err, sizeof err)) {
                    t->snapshot_active = 1;
                    snprintf(t->recovery_key, sizeof t->recovery_key, "%s",
                             doc->path ? doc->path : "");
                } else {
                    yamd_log_write(YAMD_LOG_WARN, "recovery snapshot: %s", err);
                }
                t->snapshot_next_at = now + 10.0;
            }
        } else {
            t->snapshot_armed = 0;
        }

        /* Timed autosave: optional (interval 0 disables), never while showing
         * a recovered draft the user has not decided to save yet. */
        if (app->settings.auto_save_interval > 0 && doc->modified && doc->path &&
            !t->recovered && !yamd_doc_readonly(doc)) {
            int interval = app->settings.auto_save_interval;
            if (app_timer_due(&t->autosave_armed, &t->autosave_next_at, now,
                              (double)interval)) {
                if (yamd_file_save(doc, err, sizeof err)) {
                    if (t->snapshot_active && app->recovery_dir[0])
                        app_snapshot_remove(app, app->recovery_dir, t->recovery_key);
                    t->snapshot_active = 0;
                    t->snapshot_armed = 0;
                    t->autosave_armed = 0;
                    t->recovered = 0;
                    snprintf(app->message, sizeof app->message, YAMD_T("Autosaved %.200s"),
                             yamd_file_base_name(doc->path));
                    yamd_log_write(YAMD_LOG_INFO, "%s", app->message);
                    saved = 1;
                } else {
                    int external_changed = 0;
                    if (yamd_file_check_external(doc, &external_changed) == 0 && external_changed) {
                        snprintf(app->message, sizeof app->message,
                                 "%s", YAMD_T("Autosave skipped: the file changed on disk"));
                    } else {
                        snprintf(app->message, sizeof app->message, YAMD_T("Autosave failed: %.200s"),
                                 err);
                    }
                    yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
                }
            }
        } else {
            t->autosave_armed = 0;
        }
    }
    app_slot_to_active(app);
    if (saved) yamd_app_title(app);
}

/* Carries out the conflict choice made in the shell dialog. */
static void app_apply_conflict_choice(yamd_app *app, yamd_conflict_choice choice) {
    char err[256];
    switch (choice) {
    case YAMD_CONFLICT_KEEP_MINE:
        if (!yamd_file_save_overwrite(&app->doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return;
        }
        app_recovery_clear(app, 1);
        app->recovered = 0;
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Saved, overwriting the version on disk"));
        yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
        yamd_app_title(app);
        break;
    case YAMD_CONFLICT_RELOAD_DISK:
        if (!yamd_file_reload(&app->doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return;
        }
        app_recovery_clear(app, 1);
        app->recovered = 0;
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Reloaded the version on disk"));
        yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
        yamd_app_title(app);
        break;
    case YAMD_CONFLICT_SAVE_COPY: {
        char copy[1024];
        if (!yamd_file_copy_path(app->doc.path, copy, sizeof copy)) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("cannot choose a name for the copy"));
            return;
        }
        if (!yamd_file_save_copy(&app->doc, copy, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return;
        }
        snprintf(app->message, sizeof app->message, YAMD_T("Saved a copy to %s"),
                 yamd_file_base_name(copy));
        yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
        break;
    }
    case YAMD_CONFLICT_NONE:
    default:
        break;
    }
}

/* The folder of the active document, kept in sync with the workspace. The
 * tree is scanned only while a file panel is visible (or on its first show),
 * so an app with the sidebar hidden never touches the file system here. */
/* Is `dir` the workspace root or a folder under it? Opening a file that the
 * tree already shows keeps the root, so clicking a nested file does not move
 * the tree out from under the user; a file outside the root loads its folder
 * (FR-FILE-002). */
static int app_dir_within_root(const char *dir, const char *root) {
    size_t n;
    int i;
    if (!dir || !root || !root[0] || !dir[0]) return 0;
    n = strlen(root);
    while (n > 1 && (root[n - 1] == '/' || root[n - 1] == '\\')) n--;
    if (dir[n] != '\0' && dir[n] != '/' && dir[n] != '\\') return 0;
    for (i = 0; i < (int)n; i++) {
        int a = (unsigned char)dir[i], b = (unsigned char)root[i];
        if (a == '\\' || a == '/') a = '/';
        if (b == '\\' || b == '/') b = '/';
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return 0;
    }
    return 1;
}

static void app_workspace_scan_work(void *user) {
    yamd_ws_job *job = (yamd_ws_job *)user;
    if (job->cancelled) return;
    (void)yamd_workspace_refresh_interruptible(&job->scanned, &job->cancelled);
}

/* Starts a background scan of the current root. A scan in flight is cancelled
 * (cooperatively) and its result will be dropped; without a worker or memory
 * the scan falls back to the synchronous refresh so the tree still updates. */
static void app_workspace_submit_scan(yamd_app *app) {
    yamd_ws_job *job;
    if (!app || !app->workspace.root[0]) return;
    if (app->ws_job) {
        app->ws_job->cancelled = 1;
        app->ws_job = NULL;
    }
    if (!app->tasks) app->tasks = yamd_task_queue_new();
    job = (yamd_ws_job *)calloc(1, sizeof *job);
    if (!job) {
        (void)yamd_workspace_refresh(&app->workspace);
        return;
    }
    yamd_workspace_clone_settings(&app->workspace, &job->scanned);
    if (!app->tasks || !yamd_task_queue_submit(app->tasks, app_workspace_scan_work, job)) {
        yamd_workspace_free(&job->scanned);
        free(job);
        (void)yamd_workspace_refresh(&app->workspace);
        return;
    }
    app->ws_job = job;
}

static void app_workspace_poll(yamd_app *app) {
    void *user;
    if (!app || !app->tasks) return;
    while (yamd_task_queue_poll(app->tasks, &user)) {
        yamd_ws_job *job = (yamd_ws_job *)user;
        if (!job) continue;
        if (job == app->ws_job) {
            if (!job->cancelled && job->scanned.root[0] &&
                strcmp(job->scanned.root, app->workspace.root) == 0)
                yamd_workspace_adopt(&app->workspace, &job->scanned);
            app->ws_job = NULL;
        }
        yamd_workspace_free(&job->scanned);
        free(job);
    }
}

static void app_workspace_tick(yamd_app *app) {
    char root[YAMD_WORKSPACE_PATH_MAX];
    double now = yamd_clock_now();
    int panel_files;

    app_workspace_poll(app);
    if (app->doc.path &&
        yamd_workspace_root_from_document(app->doc.path, root, sizeof root)) {
        int keep = app->workspace.root[0] && app_dir_within_root(root, app->workspace.root);
        if (!keep && strcmp(root, app->workspace.root) != 0) {
            if (app->ws_job) {
                app->ws_job->cancelled = 1;
                app->ws_job = NULL;
            }
            yamd_workspace_set_root(&app->workspace, root);
            app->workspace_check_armed = 0;
        }
    }
    panel_files = app->sidebar.visible &&
                  (app->sidebar.panel == YAMD_SIDEBAR_FILES ||
                   app->sidebar.panel == YAMD_SIDEBAR_TREE);
    if (!panel_files) {
        app->workspace_check_armed = 0;
        return;
    }
    if (!app->workspace_check_armed) {
        if (!app->workspace.scanned && !app->ws_job) app_workspace_submit_scan(app);
        app->workspace_check_armed = 1;
        app->workspace_check_at = now + 2.0;
        return;
    }
    if (now >= app->workspace_check_at) {
        app->workspace_check_at = now + 2.0;
        app_workspace_submit_scan(app);
    }
}

/* Scrolls the active view so `offset`'s block/line is at the top. Returns 1
 * when the view could scroll now, 0 when it needs a paint first (a newly
 * opened tab has no height index yet; the jump is retried on the next frame). */
static int app_try_jump_scroll(yamd_app *app, size_t offset) {
    if (!app) return 0;
    if (offset > app->doc.len) offset = app->doc.len;
    if (app->shell.render) {
        (void)yamd_doc_view_sync(&app->shell.view, &app->doc);
        return yamd_doc_view_scroll_to_offset(&app->shell.view, offset) == 0;
    }
    (void)yamd_editor_scroll_to_offset(&app->shell.editor, &app->doc, offset);
    return 1;
}

/* Moves the caret and brings the target to the top of the view (outline and
 * search-result jumps). A newly opened tab retries the scroll after its first
 * paint. */
static void app_apply_jump(yamd_app *app, size_t offset) {
    if (!app) return;
    app->doc.pending_bold = 0;
    if (offset > app->doc.len) offset = app->doc.len;
    app->doc.caret = offset;
    app->doc.anchor = offset;
    app->shell.view.goal_valid = 0;
    if (app_try_jump_scroll(app, offset)) {
        app->jump_pending = 0;
    } else {
        app->jump_pending = 1;
        app->jump_offset = offset;
    }
}

/* ---- Ctrl+Click links (FR-MD-007) -------------------------------------- */

static void app_apply_jump(yamd_app *app, size_t offset);

static int app_ascii_ieq(const char *a, const char *b) {
    if (!a || !b) return a == b;
    while (*a && *b) {
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
        if (ca != cb) return 0;
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

/* True for an address with a URI scheme (http:, https:, mailto:, ...), but not
 * for a Windows drive path (`C:\...`). */
static int app_link_is_external(const char *url) {
    return yamd_md_link_is_external(url);
}

static void app_link_percent_decode(const char *in, char *out, size_t cap) {
    char *dec = NULL;
    size_t n;
    if (!out || cap == 0) return;
    if (!in) {
        out[0] = '\0';
        return;
    }
    if (!yamd_md_percent_decode(in, strlen(in), &dec)) {
        out[0] = '\0';
        return;
    }
    n = strlen(dec);
    if (n >= cap) n = cap - 1;
    memcpy(out, dec, n);
    out[n] = '\0';
    free(dec);
}

/* Finds a heading in the active document using the shared anchor model
 * (FR-MD-026): exact anchor id, then title (exact or ASCII case-insensitive),
 * then the shared slug rule. Covers nested containers and -N duplicates with
 * no fixed 512-byte buffer. The offset is the heading line start. */
static int app_find_heading_offset(const yamd_app *app, const char *fragment, size_t *out) {
    yamd_md_options options;
    yamd_md_document *md;
    const char *text;
    char *decoded = NULL, *slug = NULL;
    yamd_md_anchor_list anchors;
    size_t i;
    int found = 0, stage;

    if (!app || !fragment || !out) return 0;
    if (fragment[0] == '#') fragment++;
    if (!yamd_md_percent_decode(fragment, strlen(fragment), &decoded)) return 0;
    if (!decoded[0]) {
        free(decoded);
        return 0;
    }
    text = yamd_doc_text(&app->doc);
    if (!text) {
        free(decoded);
        return 0;
    }
    yamd_md_options_typora(&options);
    options.defer_inlines = 0;
    md = yamd_md_parse(text, app->doc.len, &options);
    if (!md) {
        free(decoded);
        return 0;
    }
    memset(&anchors, 0, sizeof anchors);
    if (yamd_md_heading_anchors_build(md, text, app->doc.len, &anchors)) {
        slug = yamd_md_slug_from_text(decoded);
        for (stage = 0; stage < 3 && !found; stage++) {
            for (i = 0; i < anchors.count; i++) {
                const yamd_md_anchor_entry *e = &anchors.items[i];
                int hit = 0;
                if (stage == 0) {
                    hit = e->anchor_id && app_ascii_ieq(e->anchor_id, decoded);
                } else if (stage == 1) {
                    hit = e->title && (strcmp(e->title, decoded) == 0 ||
                                       app_ascii_ieq(e->title, decoded));
                } else {
                    hit = slug && e->anchor_id && strcmp(e->anchor_id, slug) == 0;
                }
                if (hit) {
                    *out = e->content_offset;
                    found = 1;
                    break;
                }
            }
        }
        free(slug);
    }
    yamd_md_anchor_list_free(&anchors);
    yamd_md_free(md);
    free(decoded);
    return found;
}

/* Resolves and opens a Ctrl+Click target. External addresses and missing local
 * files ask first (through the shell's link dialog); anchors jump within the
 * active document; an existing local file opens in a tab (and jumps to its
 * fragment when there is one). */
static void app_handle_link_click(yamd_app *app, const char *raw) {
    char target[2048], pathpart[2048], decoded[2048], resolved[2048], dir[1024];
    const char *hash, *frag;
    size_t jump = 0;
    int is_external;

    if (!app || !raw || !raw[0]) {
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Empty link target"));
        return;
    }
    snprintf(target, sizeof target, "%s", raw);
    is_external = app_link_is_external(target);
    if (is_external) {
        snprintf(app->shell.link_confirm_url, sizeof app->shell.link_confirm_url, "%s", target);
        app->shell.link_confirm_kind = 1;
        app->shell.link_confirm_open = true;
        return;
    }
    hash = strchr(target, '#');
    if (!hash || hash == target) {
        if (hash && hash[1]) {
            if (app_find_heading_offset(app, hash, &jump)) {
                app->shell.render = 1;
                app_apply_jump(app, jump);
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Jumped to heading"));
            } else {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Heading not found"));
            }
        } else {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Empty link target"));
        }
        return;
    }
    {
        size_t n = (size_t)(hash - target);
        char *q;
        if (n >= sizeof pathpart) n = sizeof pathpart - 1;
        memcpy(pathpart, target, n);
        pathpart[n] = '\0';
        q = strchr(pathpart, '?');
        if (q) *q = '\0';
        app_link_percent_decode(pathpart, decoded, sizeof decoded);
        if (strncmp(decoded, "file://", 7) == 0) {
            memmove(decoded, decoded + 7, strlen(decoded + 7) + 1);
            if (decoded[0] == '/' && isalpha((unsigned char)decoded[1]) && decoded[2] == ':')
                memmove(decoded, decoded + 1, strlen(decoded + 1) + 1);
        }
        if (!decoded[0]) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Empty link target"));
            return;
        }
        if ((isalpha((unsigned char)decoded[0]) && decoded[1] == ':') ||
            decoded[0] == '/' || decoded[0] == '\\') {
            snprintf(resolved, sizeof resolved, "%s", decoded);
        } else if (app->doc.path && yamd_image_path_dirname(app->doc.path, dir, sizeof dir)) {
            if (snprintf(resolved, sizeof resolved, "%s/%s", dir, decoded) >=
                (int)sizeof resolved) {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Link path is too long"));
                return;
            }
        } else {
            snprintf(resolved, sizeof resolved, "%s", decoded);
        }
        if (!yamd_path_exists(resolved)) {
            do { char *dst_p = app->shell.link_confirm_path;
                 size_t mn = strlen(resolved);
                 if (mn >= sizeof app->shell.link_confirm_path)
                     mn = sizeof app->shell.link_confirm_path - 1;
                 memcpy(dst_p, resolved, mn);
                 dst_p[mn] = '\0'; } while (0);
            app->shell.link_confirm_kind = 2;
            app->shell.link_confirm_open = true;
            return;
        }
        if (yamd_path_is_dir(resolved)) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("Link target is a folder"));
            return;
        }
        if (!yamd_app_open(app, resolved)) return;
        frag = hash + 1;
        if (frag[0]) {
            if (app_find_heading_offset(app, frag, &jump)) app_apply_jump(app, jump);
            else snprintf(app->message, sizeof app->message, "%s", YAMD_T("Heading not found"));
        } else {
            snprintf(app->message, sizeof app->message, YAMD_T("Opened %s"),
                     yamd_file_base_name(resolved));
        }
    }
}

/* Drag-reorder of an outline heading (docs/03 §3.4.1, FR-FILE-023): cuts the
 * source range [start, end) and inserts it at `at` as one edit, so undo brings
 * the old order back in a single step. The caret lands on the moved heading. */
static int app_apply_outline_move(yamd_app *app, size_t start, size_t end, size_t at,
                                  int top_level) {
    struct chunk {
        const char *p;
        size_t n;
    } chunks[4];
    const char *text;
    size_t len, lo, hi, flen = 0, moved_at = 0, desired = 0, actual = 0, rep_len;
    size_t cap;
    char *full;
    int nch = 0, moved_chunk, k, ok;

    if (!app || yamd_doc_readonly(&app->doc)) return 0;
    len = app->doc.len;
    if (start >= end || end > len || at > len) return 0;
    if (at == start || at == end || (at > start && at < end)) return 0;
    text = yamd_doc_text(&app->doc);
    if (!text) return 0;

    /* Raw output is the original with the moved section cut out and inserted:
     * moving earlier: prefix + [start,end) + [at,start) + suffix;
     * moving later:   prefix + [end,at) + [start,end) + suffix. */
    memset(chunks, 0, sizeof chunks);
    if (at <= start) {
        lo = at;
        hi = end;
        chunks[nch].p = text;          chunks[nch].n = at;           nch++;
        chunks[nch].p = text + start;  chunks[nch].n = end - start;  nch++;
        chunks[nch].p = text + at;     chunks[nch].n = start - at;   nch++;
        chunks[nch].p = text + end;    chunks[nch].n = len - end;    nch++;
        moved_chunk = 1;
    } else {
        lo = start;
        hi = at;
        chunks[nch].p = text;          chunks[nch].n = start;        nch++;
        chunks[nch].p = text + end;    chunks[nch].n = at - end;     nch++;
        chunks[nch].p = text + start;  chunks[nch].n = end - start;  nch++;
        chunks[nch].p = text + at;     chunks[nch].n = len - at;     nch++;
        moved_chunk = 2;
    }
    while (desired < len && text[len - 1 - desired] == '\n') desired++;
    cap = len + (desired > 16 ? desired : 16) + 16;
    full = (char *)malloc(cap);
    if (!full) return 0;

    for (k = 0; k < nch; k++) {
        if (chunks[k].n == 0) continue;
        if (top_level && flen > 0) {
            /* Keep a blank line between top-level sections: source formatting
             * might otherwise leave a heading glued to the previous line. */
            if (!(flen >= 2 && full[flen - 2] == '\n' && full[flen - 1] == '\n')) {
                if (full[flen - 1] == '\n') {
                    full[flen++] = '\n';
                } else {
                    full[flen++] = '\n';
                    full[flen++] = '\n';
                }
            }
        }
        if (k == moved_chunk) moved_at = flen;
        memcpy(full + flen, chunks[k].p, chunks[k].n);
        flen += chunks[k].n;
    }
    if (top_level) {
        /* Keep the document's own trailing newline count (a section moved to
         * the end may bring the blank line that separated its old neighbour). */
        while (actual < flen && full[flen - 1 - actual] == '\n') actual++;
        if (actual > desired) flen -= actual - desired;
        else if (actual < desired) {
            while (actual < desired && flen + 1 < cap) {
                full[flen++] = '\n';
                actual++;
            }
        }
    }
    if (flen < lo || flen < lo + (len - hi)) {
        free(full);
        return 0;
    }
    rep_len = flen - lo - (len - hi);
    ok = yamd_doc_replace(&app->doc, lo, hi, full + lo, rep_len);
    free(full);
    if (!ok) return 0;
    yamd_app_title(app);
    app_apply_jump(app, moved_at);
    return 1;
}


/* Applies a completed background save (NFR-PERF-033) once, on the frame that
 * polls it. The disk now holds the payload submitted from the document's
 * revision at submit time: when no newer edit arrived the document is clean
 * and its recovery snapshot goes; newer edits stay modified, with the file
 * identity following what was actually written. */
static void app_save_poll(yamd_app *app) {
    yamd_save_result res;
    unsigned tab_id, rev;
    char want[1024];
    int idx = -1, i;

    if (!app || !app->save_writer || !app->save_pending.active) return;
    if (!yamd_save_writer_poll(app->save_writer, &res)) return;
    tab_id = app->save_pending.tab_id;
    rev = app->save_pending.revision;
    snprintf(want, sizeof want, "%s", app->save_pending.path);
    app->save_pending.active = 0;
    app->save_pending.path[0] = '\0';
    app->save_last_ok = res.ok;
    for (i = 0; i < app->tab_count; i++) {
        if (app->tabs[i].id == tab_id) {
            idx = i;
            break;
        }
    }
    if (!res.ok) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                 res.err[0] ? res.err : YAMD_T("cannot save the file"));
        yamd_log_write(YAMD_LOG_ERROR, "%s", app->message);
        if (idx == app->active_tab) yamd_app_title(app);
        return;
    }
    if (idx >= 0) {
        int is_active = idx == app->active_tab;
        yamd_doc *doc = is_active ? &app->doc : &app->tabs[idx].doc;
        int same_path = doc->path && app_same_path(doc->path, want);
        int clear = same_path && doc->revision == rev;
        if (same_path) yamd_file_apply_save_result(doc, &res, clear);
        if (clear) {
            if (is_active) {
                app_recovery_clear(app, 1);
                app->recovered = 0;
                app->autosave_armed = 0;
                yamd_app_title(app);
            } else {
                yamd_app_tab *t = &app->tabs[idx];
                if (t->snapshot_active && app->recovery_dir[0])
                    app_snapshot_remove(app, app->recovery_dir, t->recovery_key);
                t->snapshot_active = 0;
                t->snapshot_armed = 0;
                t->autosave_armed = 0;
                t->recovered = 0;
            }
        }
    }
    if (idx >= 0) app_record_saved_version(app, app->active_tab == idx ? &app->doc : &app->tabs[idx].doc);
    snprintf(app->message, sizeof app->message, YAMD_T("Saved %s"), yamd_file_base_name(res.path));
}

int yamd_app_flush_save_writes(yamd_app *app) {
    if (!app) return 1;
    if (app->save_writer) (void)yamd_save_writer_flush(app->save_writer);
    app_save_poll(app);
    if (app->save_pending.active) return 0;
    return app->save_last_ok;
}

void yamd_app_flush_tasks(yamd_app *app) {
    if (!app) return;
    if (app->tasks) (void)yamd_task_queue_wait_idle(app->tasks);
    app_workspace_poll(app);
    yamd_shell_wait_idle(&app->shell);
}

static void app_backlinks_root(const yamd_app *app, char *root, size_t cap) {
    root[0] = '\0';
    if (!app) return;
    if (app->workspace.root[0]) {
        wiki_copy_utf8(root, cap, app->workspace.root);
    } else if (app->doc.path && app->doc.path[0]) {
        char *d = yamd_path_dirname_utf8(app->doc.path);
        if (d) { wiki_copy_utf8(root, cap, d); free(d); }
    }
}

/* Keeps the backlink index in step with the workspace while the app runs:
 * open tabs' unsaved overrides are refreshed when their revision changes,
 * finished jobs are polled every frame, and the panel scans on open (after a
 * short debounce) and lightly every 2 seconds while visible. */
static void app_backlinks_tick(yamd_app *app, double now) {
    int i, show;
    if (!app || !app->backlinks) return;
    (void)yamd_backlink_index_poll(app->backlinks);
    show = app->sidebar.visible && app->sidebar.panel == YAMD_SIDEBAR_BACKLINKS;
    if (!show) {
        app->bl_panel_open = 0;
        return;
    }
    if (!app->bl_panel_open) {
        app->bl_panel_open = 1;
        app->bl_panel_due = now + 0.4;
        return;
    }
    if (now < app->bl_panel_due) return;
    /* Refresh overrides and scan only on the debounced 2s cadence, never per
     * keystroke: reparsing a large unsaved document every frame would stall
     * typing while the panel is visible. */
    for (i = 0; i < app->tab_count; i++) {
        yamd_doc *d = app_tab_doc(app, i);
        if (d && d->path && d->path[0])
            yamd_backlink_index_set_doc_override(app->backlinks, d->path,
                                                 yamd_doc_text(d), d->len,
                                                 (unsigned long long)d->revision);
    }
    yamd_app_backlinks_refresh(app, 0);
    app->bl_panel_due = now + 2.0;
}

void yamd_app_backlinks_refresh(yamd_app *app, int force) {
    char root[1024];
    if (!app || !app->backlinks) return;
    app_backlinks_root(app, root, sizeof root);
    yamd_backlink_index_request(app->backlinks, root[0] ? root : NULL, force);
}

void yamd_app_backlinks_flush(yamd_app *app) {
    int i;
    char root[1024];
    if (!app || !app->backlinks) return;
    for (i = 0; i < app->tab_count; i++) {
        yamd_doc *d = app_tab_doc(app, i);
        if (d && d->path && d->path[0]) {
            yamd_backlink_index_set_doc_override(app->backlinks, d->path,
                                                 yamd_doc_text(d), d->len,
                                                 (unsigned long long)d->revision);
        }
    }
    app_backlinks_root(app, root, sizeof root);
    yamd_backlink_index_request(app->backlinks, root[0] ? root : NULL, 1);
    yamd_backlink_index_flush(app->backlinks);
}

yamd_shell_command yamd_app_frame(yamd_app *app, yamd_ui *ui) {
    yamd_shell_frame frame;
    yamd_shell_command cmd;
    char tab_labels[YAMD_APP_MAX_TABS][640];
    yamd_shell_tab stabs[YAMD_APP_MAX_TABS];
    int i, ntabs;

    /* Keep the application chrome (CUI menus, sidebar, tabs, status bar, dialogs,
     * and the OS title bar frame) in sync with shell.dark when it changes, while
     * leaving direct yamd_ui_set_dark calls untouched between changes. */
    if (app->dark_synced != (app->shell.dark != 0)) {
        yamd_ui_set_dark(ui, app->shell.dark != 0);
        app->dark_synced = app->shell.dark != 0;
    }
    app_poll_external(app);
    app_upload_poll(app);
    app_export_poll(app);
    app_update_poll(app);
    app_update_auto(app);
    if (app->jump_pending) {
        if (app_try_jump_scroll(app, app->jump_offset)) app->jump_pending = 0;
    }
    app_workspace_tick(app);
    /* The title bar's restore button or the OS can leave fullscreen without
     * the command; the shell checkbox follows the window's actual state. */
    if (ui) app->shell.fullscreen = yamd_ui_fullscreen(ui) ? 1 : 0;
    app->ui = ui;
    if (!app->settings.emoji_autocomplete) app->shell.emoji_open = 0;
    app->shell.status_reading_wpm = app->settings.reading_wpm;
    app->shell.selection_toolbar_on = app->settings.selection_toolbar != 0;
    app->shell.doc_remote_images = yamd_app_remote_images_active(app);
    yamd_doc_view_set_remote_images(&app->shell.view, app->shell.doc_remote_images);
    /* FR-MD-026 `[[` index lifecycle: own queue, immutable snapshot poll. */
    if (!app->wiki_index) {
        app->wiki_index = (yamd_wiki_index *)calloc(1, sizeof *app->wiki_index);
        if (app->wiki_index) yamd_wiki_index_init(app->wiki_index);
    }
    {
        char root[1024] = "";
        if (app->workspace.root[0]) {
            wiki_copy_utf8(root, sizeof root, app->workspace.root);
        } else if (app->doc.path && app->doc.path[0]) {
            char *d = yamd_path_dirname_utf8(app->doc.path);
            if (d) { wiki_copy_utf8(root, sizeof root, d); free(d); }
        }
        {
            double now = yamd_clock_now();
            if (app->wiki_index && strcmp(root, app->wiki_index_root) != 0) {
                wiki_copy_utf8(app->wiki_index_root, sizeof app->wiki_index_root, root);
                yamd_wiki_index_request(app->wiki_index, root[0] ? root : NULL);
                app->wiki_rescan_due = now + 2.0;
            } else if (app->wiki_index && app->shell.wiki_open && now >= app->wiki_rescan_due) {
                /* Picker is open: periodically rescan the same root so files
                 * created or renamed on disk appear without switching tabs. */
                yamd_wiki_index_request(app->wiki_index, root[0] ? root : NULL);
                app->wiki_rescan_due = now + 2.0;
            }
        }
        if (app->wiki_index) yamd_wiki_index_poll(app->wiki_index);
        app_backlinks_tick(app, yamd_clock_now());
    }
    if (app->shell.wiki_open) app_wiki_refresh(app);
    app_slash_revalidate(app);
    ntabs = app->tab_count;
    if (ntabs < 1) ntabs = 1;
    if (ntabs > YAMD_APP_MAX_TABS) ntabs = YAMD_APP_MAX_TABS;
    for (i = 0; i < ntabs; i++) {
        yamd_doc *d = app_tab_doc(app, i);
        const char *base = d && d->path ? yamd_file_base_name(d->path) : YAMD_T("Untitled");
        /* "##tab<id>" is CUI's hidden key: the caption shows only the name,
         * while the tab's identity survives a rename/save. */
        snprintf(tab_labels[i], sizeof tab_labels[i], "%s##tab%u", base,
                 app->tabs[i].id ? app->tabs[i].id : (unsigned)(i + 1));
        stabs[i].title = tab_labels[i];
        stabs[i].dirty = d && d->modified ? 1 : 0;
    }
    frame.doc = &app->doc;
    frame.title = yamd_app_title(app);
    frame.status = app->message[0] ? app->message : NULL;
    frame.tabs = stabs;
    frame.tab_count = ntabs;
    frame.active_tab = app->active_tab;
    {
        yamd_shell_sidebar sb;
        sb.visible = app->sidebar.visible;
        sb.panel = app->sidebar.panel;
        sb.ratio = &app->sidebar.ratio;
        frame.sidebar = &sb;
        frame.workspace = &app->workspace;
        frame.active_tab_id =
            (app->active_tab >= 0 && app->active_tab < app->tab_count)
                ? app->tabs[app->active_tab].id
                : 0;
        {
            int udone = 0, utotal = 0;
            frame.upload_active = yamd_app_upload_progress(app, &udone, &utotal);
            frame.upload_done = udone;
            frame.upload_total = utotal;
        }
        {
            int eprogress = 0;
            const char *ename = NULL;
            frame.export_active = yamd_app_export_progress(app, &eprogress, &ename);
            frame.export_progress = eprogress;
            frame.export_name = ename;
        }
        {
            yamd_backlinks_view bv;
            yamd_backlink_result br;
            int show_bl = app->sidebar.visible && app->sidebar.panel == YAMD_SIDEBAR_BACKLINKS;
            memset(&bv, 0, sizeof bv);
            memset(&br, 0, sizeof br);
            if (show_bl) {
                const char *dp = app->doc.path && app->doc.path[0] ? app->doc.path : NULL;
                bv.doc_label = dp ? yamd_file_base_name(dp) : "";
                bv.loading = app->backlinks ? app->backlinks->loading : 0;
                if (dp && app->backlinks) {
                    if (!app->bl_cache_valid || strcmp(app->bl_target, dp) != 0 ||
                        app->bl_index_serial != app->backlinks->change_serial ||
                        app->bl_doc_revision != app->doc.revision) {
                        free(app->bl_items);
                        app->bl_items = NULL;
                        app->bl_count = app->bl_total = 0;
                        if (yamd_backlink_index_query(app->backlinks, dp, &br)) {
                            app->bl_items = br.items;
                            app->bl_count = (int)br.count;
                            app->bl_total = (int)br.total_count;
                        }
                        wiki_copy_utf8(app->bl_target, sizeof app->bl_target, dp);
                        app->bl_index_serial = app->backlinks->change_serial;
                        app->bl_doc_revision = app->doc.revision;
                        app->bl_cache_valid = 1;
                    }
                    bv.items = app->bl_items;
                    bv.count = app->bl_count;
                    bv.total_count = app->bl_total;
                }
            }
            frame.backlinks = show_bl ? &bv : NULL;
            cmd = yamd_shell_build(&app->shell, ui, &frame);
        }
    }
    if (app->shell.backlink_refresh_request) {
        app->shell.backlink_refresh_request = 0;
        yamd_app_backlinks_refresh(app, 1);
    }
    if (app->shell.backlink_jump_request > 0) {
        int bi = app->shell.backlink_jump_request - 1;
        app->shell.backlink_jump_request = 0;
        if (bi < app->bl_count && app->bl_items) {
            const char *src = app->bl_items[bi].source_abs_path;
            size_t off = app->bl_items[bi].source_offset;
            int same = app->doc.path && yamd_path_same_file_utf8(app->doc.path, src);
            if (!same && (!src || !src[0] || !yamd_path_exists(src))) {
                snprintf(app->message, sizeof app->message, "%s",
                         YAMD_T("Source file no longer exists"));
            } else if (!same && !yamd_app_open(app, src)) {
                if (!app->message[0])
                    snprintf(app->message, sizeof app->message, "%s",
                             YAMD_T("Source file no longer exists"));
            } else if (same || (app->doc.path && yamd_path_same_file_utf8(app->doc.path, src))) {
                app_apply_jump(app, off);
            }
        }
    }
    if (app->shell.slash_commit_index >= 0) {
        int chosen = app->shell.slash_commit_index;
        app->shell.slash_commit_index = -1;
        if (app->shell.slash_open) (void)app_slash_commit(app, chosen);
    }
    if (app->shell.wiki_open && app->shell.wiki_chosen >= 0) {
        int chosen = app->shell.wiki_chosen;
        app->shell.wiki_chosen = -1;
        (void)app_wiki_commit_index(app, chosen);
    }
    if (app->shell.toolbar_cmd != 0) {
        yamd_command tc = (yamd_command)app->shell.toolbar_cmd;
        app->shell.toolbar_cmd = 0;
        if (yamd_app_command(app, tc)) yamd_app_title(app);
    }
    if (app->shell.find_open) {
        int action;
        if (app->shell.find_count_dirty)
            yamd_app_find_refresh(app, 1);
        else if (app->shell.find_last_rev != app->doc.revision)
            yamd_app_find_refresh(app, 0);
        action = app->shell.find_action;
        app->shell.find_action = YAMD_FIND_ACT_NONE;
        switch (action) {
        case YAMD_FIND_ACT_NEXT: yamd_app_find_refresh(app, 2); break;
        case YAMD_FIND_ACT_PREV: yamd_app_find_refresh(app, 3); break;
        case YAMD_FIND_ACT_REPLACE_ONE: app_find_replace_one(app); break;
        case YAMD_FIND_ACT_REPLACE_ALL: app_find_replace_all(app); break;
        default: break;
        }
    } else {
        app->shell.find_action = YAMD_FIND_ACT_NONE;
    }
    /* The Flat checkbox lives in the outline panel; its state belongs to the
     * sidebar session state (written by the delayed session writer). */
    if (app->shell.outline_flat != app->sidebar.outline_flat)
        app->sidebar.outline_flat = app->shell.outline_flat ? 1 : 0;
    if (app->shell.workspace_rescan_request) {
        app->shell.workspace_rescan_request = 0;
        app_workspace_submit_scan(app);
    }
    if (app->shell.conflict_choice != YAMD_CONFLICT_NONE) {
        yamd_conflict_choice choice = app->shell.conflict_choice;
        app->shell.conflict_choice = YAMD_CONFLICT_NONE;
        app_apply_conflict_choice(app, choice);
    }
    if (app->shell.tab_move_from >= 0 && app->shell.tab_move_to >= 0) {
        int move_from = app->shell.tab_move_from;
        int move_to = app->shell.tab_move_to;
        app->shell.tab_move_from = -1;
        app->shell.tab_move_to = -1;
        (void)yamd_app_move_tab(app, move_from, move_to);
    }
    if (app->shell.tab_select_request >= 0) {
        int select_index = app->shell.tab_select_request;
        app->shell.tab_select_request = -1;
        if (select_index >= 0 && select_index < app->tab_count)
            (void)yamd_app_select_tab(app, select_index);
    }
    if (app->shell.tab_close_request >= 0) {
        int close_index = app->shell.tab_close_request;
        app->shell.tab_close_request = -1;
        (void)yamd_app_request_close_tab(app, close_index);
    }
    if (app->shell.close_choice != YAMD_CLOSE_NONE) {
        yamd_close_choice choice = app->shell.close_choice;
        app->shell.close_choice = YAMD_CLOSE_NONE;
        app_apply_close_choice(app, choice);
    }
    if (app->close_save_after_index >= 0 && !app->shell.save_as_picker_open) {
        int index = app->close_save_after_index;
        int was_quit = app->close_save_was_quit;
        yamd_doc *doc = index < app->tab_count ? app_tab_doc(app, index) : NULL;
        app->close_save_after_index = -1;
        app->close_save_was_quit = 0;
        if (doc && doc->path && !doc->modified) {
            if (was_quit) app_quit_step(app);
            else app_close_tab_now(app, index);
        }
    }
    if (app->quit_requested && !app->shell.close_prompt_open &&
        app->close_save_after_index < 0) {
        app->quit_cursor = 0;
        app_quit_step(app);
    }
    /* A panel clicked in the sidebar nav selects it and keeps the sidebar up
     * (if it was visible the click could reach it, so this is the same state;
     * a menu command below brings a hidden sidebar back). */
    if (app->shell.sidebar_panel_request >= 0) {
        int panel = app->shell.sidebar_panel_request;
        app->shell.sidebar_panel_request = -1;
        if (panel >= YAMD_SIDEBAR_OUTLINE && panel <= YAMD_SIDEBAR_BACKLINKS) {
            app->sidebar.panel = panel;
            app->sidebar.visible = 1;
        }
    }
    /* A file chosen in the file list/tree, or a search result: open or switch
     * to its tab and, for a search match, place the caret and scroll there. */
    if (app->shell.file_open_pending) {
        char path[1024];
        size_t offset = app->shell.file_open_offset;
        int has_offset = app->shell.file_open_has_offset;
        snprintf(path, sizeof path, "%s", app->shell.file_open_path);
        app->shell.file_open_pending = 0;
        app->shell.file_open_has_offset = 0;
        if (path[0]) {
            int same = app->doc.path && app_same_path(app->doc.path, path);
            if (!same) {
                if (!yamd_app_open(app, path)) {
                    yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
                }
            }
            if (has_offset && app->doc.path && app_same_path(app->doc.path, path))
                app_apply_jump(app, offset);
        }
    }
    if (app->shell.link_click_pending) {
        char target[2048];
        snprintf(target, sizeof target, "%s", app->shell.link_click_target);
        app->shell.link_click_pending = 0;
        app->shell.link_click_target[0] = '\0';
        app_handle_link_click(app, target);
    }
    if (app->shell.link_open_pending) {
        char target[2048];
        snprintf(target, sizeof target, "%s", app->shell.link_open_target);
        app->shell.link_open_pending = 0;
        app->shell.link_open_target[0] = '\0';
        if (target[0]) {
            if (yamd_ui_open_url(app->ui, target) != 0) {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Opened link"));
                /* Log only the operation, never the URL from the document (NFR-SEC-005). */
                yamd_log_write(YAMD_LOG_INFO, "link: opened external url");
            } else {
                snprintf(app->message, sizeof app->message, "%s", YAMD_T("Could not open link"));
            }
        }
    }
    if (app->shell.link_create_pending) {
        char path[1024];
        snprintf(path, sizeof path, "%s", app->shell.link_create_path);
        app->shell.link_create_pending = 0;
        app->shell.link_create_path[0] = '\0';
        if (path[0] && yamd_app_open(app, path))
            snprintf(app->message, sizeof app->message, YAMD_T("Created %s"),
                     yamd_file_base_name(path));
    }
    if (app->shell.spell_replace_pending) {
        char word[128], with[128];
        size_t ss = app->shell.spell_replace_start, se = app->shell.spell_replace_end;
        const char *text;
        int ok = 0;
        snprintf(word, sizeof word, "%s", app->shell.spell_replace_word);
        snprintf(with, sizeof with, "%s", app->shell.spell_replace_with);
        app->shell.spell_replace_pending = 0;
        if (yamd_doc_readonly(&app->doc)) {
            snprintf(app->message, sizeof app->message,
                     "%s", YAMD_T("Read-only mode: this command is unavailable"));
        } else if (word[0] && with[0] && ss <= se && se <= app->doc.len &&
                   (text = yamd_doc_text(&app->doc)) != NULL &&
                   se - ss == strlen(word) && memcmp(text + ss, word, se - ss) == 0) {
            yamd_doc_begin_transaction(&app->doc);
            ok = yamd_doc_replace(&app->doc, ss, se, with, strlen(with));
            yamd_doc_end_transaction(&app->doc);
            if (ok) {
                yamd_app_title(app);
                app_apply_jump(app, ss + strlen(with));
                snprintf(app->message, sizeof app->message,
                         YAMD_T("Replaced \"%s\" with \"%s\""), word, with);
            } else {
                snprintf(app->message, sizeof app->message, "%s",
                         YAMD_T("Could not replace the word"));
            }
        } else {
            snprintf(app->message, sizeof app->message, "%s",
                     YAMD_T("The text changed; spelling suggestion was not applied"));
        }
    }
    if (app->shell.spell_learn_pending) {
        char word[128], learned[1200], dir[1024];
        size_t wl;
        snprintf(word, sizeof word, "%s", app->shell.spell_learn_word);
        app->shell.spell_learn_pending = 0;
        app->shell.spell_learn_word[0] = '\0';
        wl = strlen(word);
        learned[0] = '\0';
        if (app->spell && wl > 0) {
            if (app->settings_path[0] &&
                yamd_image_path_dirname(app->settings_path, dir, sizeof dir) && dir[0])
                snprintf(learned, sizeof learned, "%s/spell-learned.txt", dir);
            if (yamd_spell_learn(app->spell, word, wl)) {
                yamd_doc_view_refresh_spell(&app->shell.view);
                snprintf(app->message, sizeof app->message, YAMD_T("Learned \"%s\""), word);
            } else {
                snprintf(app->message, sizeof app->message, "%s",
                         YAMD_T("Could not learn the word"));
            }
        }
    }
    if (app->shell.save_as_pending) {
        char path[1024];
        snprintf(path, sizeof path, "%s", app->shell.save_as_path);
        app->shell.save_as_pending = 0;
        app->shell.save_as_path[0] = '\0';
        if (path[0]) (void)yamd_app_save_as(app, path);
    }
    if (app->shell.export_request_pending) {
        int mode = app->shell.export_request_pending;
        app->shell.export_request_pending = 0;
        if (mode == 2) {
            /* Export with last settings ignores the dialog's edits, applies
             * the document's front matter, and writes straight to the default
             * export folder when the target does not exist yet. */
            (void)app_export_last_start(app);
        } else if (mode == 3) {
            /* External command (FR-IO-007): the picker asks for the command's
             * output file; the app validates the configured template first. */
            if (app_external_command_ok(app)) {
                app->shell.export_external = 1;
                if (!app_open_export_picker(app)) app->shell.export_external = 0;
            }
        } else {
            app->shell.export_remember = 1;
            (void)app_open_export_picker(app);
        }
    }
    if (app->shell.export_pending) {
        char path[1024];
        int external = app->shell.export_external;
        snprintf(path, sizeof path, "%s", app->shell.export_path);
        app->shell.export_pending = 0;
        app->shell.export_path[0] = '\0';
        app->shell.export_external = 0;
        if (path[0]) {
            if (external)
                (void)app_external_start(app, path);
            else
                (void)app_export_start(app, path, &app->shell.export_work,
                                       app->shell.export_remember);
        }
    }
    if (app->shell.fs_request_pending) {
        int kind = app->shell.fs_request_kind;
        char target[1024], name[256];
        snprintf(target, sizeof target, "%s", app->shell.fs_request_target);
        snprintf(name, sizeof name, "%s", app->shell.fs_request_name);
        app->shell.fs_request_pending = 0;
        app->shell.fs_request_kind = YAMD_FSOP_NONE;
        (void)yamd_app_fs_operation(app, (yamd_fsop_kind)kind, target, name);
        yamd_app_title(app);
    }
    if (app->shell.image_insert_pending) {
        char path[1024];
        snprintf(path, sizeof path, "%s", app->shell.image_insert_path);
        app->shell.image_insert_pending = 0;
        app->shell.image_insert_path[0] = '\0';
        if (path[0]) (void)yamd_app_insert_image_file(app, path);
    }
    if (app->shell.image_drop_pending) {
        char path[1024];
        snprintf(path, sizeof path, "%s", app->shell.image_drop_path);
        app->shell.image_drop_pending = 0;
        app->shell.image_drop_path[0] = '\0';
        if (path[0]) (void)yamd_app_insert_image_file(app, path);
    }
    if (app->shell.image_resize_pending) {
        size_t start = app->shell.image_resize_pending_start;
        size_t end = app->shell.image_resize_pending_end;
        int w = app->shell.image_resize_pending_w;
        int h = app->shell.image_resize_pending_h;
        app->shell.image_resize_pending = 0;
        if (!yamd_doc_readonly(&app->doc) &&
            yamd_image_resize_in_doc(&app->doc, start, end, w, h)) {
            app->shell.image_selected = 0;
            yamd_app_title(app);
        }
    }
    if (app->shell.upload_confirm_result != 0) {
        int result = app->shell.upload_confirm_result;
        app->shell.upload_confirm_result = 0;
        (void)app_upload_pending_finish(app, result > 0);
    }
    if (app->shell.external_confirm_result != 0) {
        int result = app->shell.external_confirm_result;
        app->shell.external_confirm_result = 0;
        app_external_confirm_finish(app, result > 0);
    }
    if (app->shell.upload_cancel_request) {
        app->shell.upload_cancel_request = 0;
        (void)yamd_app_cancel_upload(app);
    }
    if (app->shell.export_cancel_request) {
        app->shell.export_cancel_request = 0;
        (void)yamd_app_cancel_export(app);
    }
    if (app->shell.update_retry_pending) {
        app->shell.update_retry_pending = 0;
        (void)app_update_start_check(app, 1);
    }
    if (app->shell.update_download_pending) {
        app->shell.update_download_pending = 0;
        (void)app_update_start_download(app);
    }
    if (app->shell.update_cancel_pending) {
        app->shell.update_cancel_pending = 0;
        if (app->update_job && app->update_job->kind == 1)
            app_upload_flag_set(&app->update_job->cancel);
    }
    if (app->shell.update_apply_pending) {
        app->shell.update_apply_pending = 0;
        app_update_install(app);
    }
    if (app->shell.image_op_pending) {
        yamd_image_op op = app->shell.image_op;
        int rule = app->shell.image_op_rule, preset = app->shell.image_op_preset;
        char op_root[1024], op_folder[1024], op_command[1024];
        snprintf(op_root, sizeof op_root, "%s", app->shell.image_op_root);
        snprintf(op_folder, sizeof op_folder, "%s", app->shell.image_op_folder);
        snprintf(op_command, sizeof op_command, "%s", app->shell.image_op_command);
        app->shell.image_op_pending = 0;
        app->shell.image_op = YAMD_IMAGE_OP_NONE;
        (void)app_image_op_apply(app, op, rule, op_root, op_folder, preset, op_command);
    }
    if (app->shell.preferences_save_pending || app->shell.preferences_clear_pending) {
        int save = app->shell.preferences_save_pending;
        int clear = app->shell.preferences_clear_pending;
        int scope = app->shell.preferences_scope;
        int page = app->shell.preferences_save_page;
        app->shell.preferences_save_pending = 0;
        app->shell.preferences_clear_pending = 0;
        if (clear) {
            (void)app_preferences_clear_doc(app);
        } else if (save && scope == 1 && page == YAMD_PREF_PAGE_IMAGE) {
            /* Save the global pages too so edits made there are not dropped,
             * then write the document overrides. */
            if (app_preferences_apply(app)) {
                (void)app_preferences_apply_doc(app, app->shell.preferences_rule,
                                                app->shell.preferences_folder,
                                                app->shell.preferences_relative ? 1 : 0,
                                                app->shell.preferences_dot_prefix ? 1 : 0);
            }
        } else if (save) {
            (void)app_preferences_apply(app);
        }
    }
    if (app->shell.outline_move_pending) {
        size_t start = app->shell.outline_move_start;
        size_t end = app->shell.outline_move_end;
        size_t at = app->shell.outline_move_at;
        int top_level = app->shell.outline_move_top_level;
        app->shell.outline_move_pending = 0;
        (void)app_apply_outline_move(app, start, end, at, top_level);
    }
    if (app->shell.outline_jump_pending) {
        size_t offset = app->shell.outline_jump_offset;
        app->shell.outline_jump_pending = 0;
        app_apply_jump(app, offset);
    }
    /* Put the caret where the click asked before applying a pending language
     * edit: the language edit shifts positions after the fence line by its
     * length delta, so a literal-start offset placed first survives as the new
     * literal start; placed afterwards it would point inside the fence text. */
    if (app->shell.code_focus_pending) {
        size_t at = app->shell.code_focus_offset;
        app->shell.code_focus_pending = 0;
        if (at > app->doc.len) at = app->doc.len;
        app->doc.caret = app->doc.anchor = at;
    }
    if (app->shell.code_lang_pending) {
        int bi = app->shell.code_lang_pending_block;
        char lang[128], cleaned[64];
        snprintf(lang, sizeof lang, "%s", app->shell.code_lang_pending_value);
        app->shell.code_lang_pending = 0;
        app->shell.code_lang_pending_value[0] = '\0';
        if (!yamd_doc_readonly(&app->doc) && yamd_edit_set_code_language(&app->doc, bi, lang)) {
            /* Remember the last language chosen for the next new block
             * (FR-CODE-007); an empty token keeps the previous one. */
            if (yamd_settings_clean_language(lang, cleaned, sizeof cleaned) && cleaned[0] &&
                strcmp(app->settings.code_last_language, cleaned) != 0) {
                snprintf(app->settings.code_last_language,
                         sizeof app->settings.code_last_language, "%s", cleaned);
                if (app->settings_path[0])
                    (void)yamd_settings_save(&app->settings, app->settings_path);
            }
            yamd_app_title(app);
        }
    }
    if (app->shell.code_copy_pending) {
        app->shell.code_copy_pending = 0;
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("Copied code"));
    }
    if (app->shell.table_insert_pending) {
        int rows = app->shell.table_pending_rows;
        int cols = app->shell.table_pending_cols;
        app->shell.table_insert_pending = 0;
        app->shell.table_pending_rows = 0;
        app->shell.table_pending_cols = 0;
        if (!yamd_doc_readonly(&app->doc) && yamd_edit_insert_table(&app->doc, rows, cols))
            yamd_app_title(app);
    }
    if (app->shell.table_resize_pending) {
        size_t start = app->shell.table_resize_pending_start;
        int col = app->shell.table_resize_pending_col;
        double dx = app->shell.table_resize_pending_dx;
        double width = app->shell.table_resize_pending_width;
        app->shell.table_resize_pending = 0;
        if (!yamd_doc_readonly(&app->doc) &&
            yamd_edit_table_resize_col(&app->doc, start, col, dx, width))
            yamd_app_title(app);
    }
    if (app->shell.table_op_pending) {
        yamd_table_op op = app->shell.table_op;
        size_t start = app->shell.table_op_start;
        int row = app->shell.table_op_row, col = app->shell.table_op_col;
        int a = app->shell.table_op_a, b = app->shell.table_op_b;
        int changed = 0;
        app->shell.table_op_pending = 0;
        app->shell.table_op = YAMD_TABLE_OP_NONE;
        if (!yamd_doc_readonly(&app->doc)) {
            if (op == YAMD_TABLE_OP_ALIGN_LEFT || op == YAMD_TABLE_OP_ALIGN_CENTER ||
                op == YAMD_TABLE_OP_ALIGN_RIGHT) {
                changed = yamd_edit_table_set_align(
                    &app->doc, start, col, op == YAMD_TABLE_OP_ALIGN_LEFT ? 1
                                           : op == YAMD_TABLE_OP_ALIGN_CENTER ? 2
                                                                              : 3);
            } else if (op == YAMD_TABLE_OP_DELETE_TABLE) {
                changed = yamd_edit_table_delete_table(&app->doc, start);
            } else if (op == YAMD_TABLE_OP_MOVE_ROW) {
                changed = yamd_edit_table_move_body_row(&app->doc, start, a, b);
            } else if (op == YAMD_TABLE_OP_MOVE_COL) {
                changed = yamd_edit_table_move_col(&app->doc, start, a, b);
            } else if (op >= YAMD_TABLE_OP_ADD_ROW && op <= YAMD_TABLE_OP_DELETE_COL) {
                size_t pos = 0, old_caret = app->doc.caret, old_anchor = app->doc.anchor;
                if (yamd_table_cell_position(&app->doc, start, row, col, &pos)) {
                    app->doc.caret = app->doc.anchor = pos;
                    if (op == YAMD_TABLE_OP_ADD_ROW)
                        changed = yamd_edit_table_insert_row(&app->doc, 0);
                    else if (op == YAMD_TABLE_OP_DELETE_ROW)
                        changed = yamd_edit_table_delete_row(&app->doc);
                    else if (op == YAMD_TABLE_OP_ADD_COL)
                        changed = yamd_edit_table_insert_col(&app->doc, 1);
                    else
                        changed = yamd_edit_table_delete_col(&app->doc);
                    if (!changed) {
                        app->doc.caret = old_caret;
                        app->doc.anchor = old_anchor;
                    }
                }
            }
            if (changed) yamd_app_title(app);
        }
    }
    if (app->shell.table_count_pending) {
        int kind = app->shell.table_count_pending_kind;
        int count = app->shell.table_count_pending_count;
        size_t start = app->shell.table_count_pending_start;
        int row = app->shell.table_count_pending_row;
        int col = app->shell.table_count_pending_col;
        app->shell.table_count_pending = 0;
        if (!yamd_doc_readonly(&app->doc) && count > 0) {
            size_t pos = 0, old_caret = app->doc.caret, old_anchor = app->doc.anchor;
            if (yamd_table_cell_position(&app->doc, start, row, col, &pos)) {
                int changed;
                app->doc.caret = app->doc.anchor = pos;
                changed = kind == 0 ? yamd_edit_table_insert_rows(&app->doc, 0, count)
                                    : yamd_edit_table_insert_cols(&app->doc, 1, count);
                if (!changed) {
                    app->doc.caret = old_caret;
                    app->doc.anchor = old_anchor;
                } else {
                    yamd_app_title(app);
                }
            }
        }
    }
    /* FR-WYS-024: an Alt+drag release hands the previewed cursor set here; the
     * set is applied after the frame because frame.doc is const. */
    if (app->shell.cursor_set_pending) {
        app->shell.cursor_set_pending = 0;
        app->doc.pending_bold = 0;
        app->shell.emoji_open = 0;
        app->shell.emoji_count = 0;
        if (app->shell.pending_cursors.count >= 1)
            (void)yamd_doc_set_cursors(&app->doc, &app->shell.pending_cursors);
        app_mc_reveal(app);
    }
    if (app->shell.caret_limit_pending) {
        app->shell.caret_limit_pending = 0;
        snprintf(app->message, sizeof app->message, YAMD_T("Too many carets (limit %d)"),
                 YAMD_MULTI_CARET_MAX);
    }
    /* A click in the document: the shell says which byte, the document moves the
     * caret there. The caret belongs to the text, so it is the app that applies
     * it - `frame.doc` is const so that a view cannot move the caret behind the
     * app's back, and moving a caret is not an edit, so nothing is marked
     * modified. */
    if (app->shell.click_pending) {
        app->shell.click_pending = 0;
        app->doc.pending_bold = 0;
        app->doc.caret = app->shell.click_offset;
        if (app->shell.click_set_anchor) app->doc.anchor = app->shell.click_anchor;
        /* FR-WYS-024: an ordinary click leaves multi-cursor mode. */
        if (app->doc.cursors.count > 1)
            (void)yamd_caret_set_clear_to_single(&app->doc.cursors, app->doc.anchor,
                                                 app->doc.caret);
        else if (app->doc.cursors.count == 1) {
            app->doc.cursors.items[0].anchor = app->doc.anchor;
            app->doc.cursors.items[0].caret = app->doc.caret;
        }
    }
    if (app->shell.task_toggle_pending) {
        app->shell.task_toggle_pending = 0;
        if (!yamd_doc_readonly(&app->doc) &&
            yamd_edit_toggle_task(&app->doc, app->shell.task_toggle_at))
            yamd_app_title(app);
    }
    yamd_ui_dispatch(ui, route_input, app);
    /* A background save that finished since the last frame is applied before
     * the recovery timer runs (its snapshot may be removed by the completion). */
    app_save_poll(app);
    /* After input: an edit made this frame gets its first recovery snapshot in
     * the same frame, so a kill before the next frame still recovers it. */
    app_file_timers(app);
    app_session_tick(app);
    return cmd;
}

/* Copies `base` and applies the document's front matter export overrides
 * (FR-IO-011), keeping the format in range. */
static void app_export_effective(yamd_app *app, const yamd_export_options *base,
                                 yamd_export_options *out) {
    const char *text;
    *out = *base;
    text = yamd_doc_text(&app->doc);
    (void)yamd_export_apply_front_matter(text ? text : "", text ? app->doc.len : 0, out);
}

static int app_path_exists(const char *path) {
    const yamd_fs *fs = yamd_fs_active();
    if (!path || !path[0]) return 0;
    if (fs && fs->stat_file) {
        uint64_t size = 0;
        int64_t mtime = 0;
        return fs->stat_file(fs->user, path, &size, &mtime) == YAMD_FS_OK;
    }
    if (fs && fs->read_file) {
        char *data = NULL;
        size_t len = 0;
        int found = fs->read_file(fs->user, path, &data, &len) == YAMD_FS_OK;
        free(data);
        return found;
    }
    return 0;
}

/* Default output path for Export with last settings: <export_dir or document
 * folder>/<base>.<ext>. Returns 0 when the document has no folder and no
 * export folder is configured (the caller then opens the save picker). */
static const char *app_export_extension(const yamd_export_options *o) {
    if (!o) return NULL;
    if (o->format == YAMD_EXPORT_IMAGE) return yamd_image_format_extension(o->image_format);
    return yamd_export_format_extension(o->format);
}

static int app_export_default_path(yamd_app *app, const yamd_export_options *o, char *out,
                                   size_t cap) {
    char dir[1024], name[256];
    const char *base, *ext, *d = NULL;
    char *dot;
    size_t dlen, nlen;

    if (!out || cap == 0) return 0;
    out[0] = '\0';
    ext = app_export_extension(o);
    if (!ext) return 0;
    if (app->settings.export_dir[0]) {
        d = app->settings.export_dir;
    } else if (app->doc.path && app->doc.path[0]) {
        if (yamd_workspace_root_from_document(app->doc.path, dir, sizeof dir)) d = dir;
    } else if (app->workspace.root[0]) {
        d = app->workspace.root;
    }
    if (!d || !d[0]) return 0;
    base = app->doc.path ? yamd_file_base_name(app->doc.path) : YAMD_T("Untitled.md");
    snprintf(name, sizeof name, "%s", base);
    dot = strrchr(name, '.');
    if (dot && dot != name) *dot = '\0';
    if (strlen(name) + 1 + strlen(ext) + 1 > sizeof name) return 0;
    strncat(name, ".", sizeof name - strlen(name) - 1);
    strncat(name, ext, sizeof name - strlen(name) - 1);
    dlen = strlen(d);
    nlen = strlen(name);
    if (dlen + (d[dlen - 1] == '/' || d[dlen - 1] == '\\' ? 0 : 1) + nlen + 1 > cap) return 0;
    memcpy(out, d, dlen);
    if (d[dlen - 1] != '/' && d[dlen - 1] != '\\') out[dlen++] = '/';
    memcpy(out + dlen, name, nlen + 1);
    return 1;
}

/* Export HTML (FR-IO-002, File > Export): writes the active document through
 * the HTML export service with the saved last-export options (front matter
 * overrides applied). Synchronous; the dialog's exports run on a worker. */
int yamd_app_export_html(yamd_app *app, const char *path) {
    yamd_export_options eff;
    yamd_export_job *job;
    int ok;

    if (!app || !path || !path[0]) {
        if (app) snprintf(app->message, sizeof app->message, "%s", YAMD_T("no file name given"));
        return 0;
    }
    app_export_effective(app, &app->settings.export_opts, &eff);
    if (!app_export_validate(app, &eff)) return 0;
    job = app_export_job_new(app, path, &eff, 0);
    if (!job) {
        if (!app->message[0]) snprintf(app->message, sizeof app->message, "%s", YAMD_T("out of memory"));
        return 0;
    }
    app_export_work(job);
    ok = job->ok;
    if (ok) {
        snprintf(app->message, sizeof app->message, YAMD_T("Exported %s"), job->name);
    } else {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                 job->err[0] ? job->err : YAMD_T("Export failed"));
        yamd_log_write(YAMD_LOG_ERROR, "%s", app->message);
    }
    app_export_job_free(job);
    return ok;
}

/* Opens the export save picker with a default name derived from the document
 * name and the working format's extension. The shell picks the title and file
 * filter for HTML or PDF; the picker starts in the configured export folder
 * when set, else the document folder. */
static int app_open_export_picker(yamd_app *app) {
    char dir[1024], name[256];
    const char *d = NULL;
    const char *base;
    const char *ext;
    char *dot;
    int format = app->shell.export_work.format;

    if (!yamd_export_format_available(format)) {
        const char *label = yamd_export_format_label(format);
        snprintf(app->message, sizeof app->message, YAMD_T("%s export is not available yet"),
                 label ? YAMD_T(label) : YAMD_T("This"));
        return 0;
    }
    dir[0] = '\0';
    if (app->settings.export_dir[0]) {
        snprintf(dir, sizeof dir, "%s", app->settings.export_dir);
        d = dir;
    } else if (app->doc.path && app->doc.path[0]) {
        if (yamd_workspace_root_from_document(app->doc.path, dir, sizeof dir)) d = dir;
    } else if (app->workspace.root[0]) {
        snprintf(dir, sizeof dir, "%s", app->workspace.root);
        d = dir;
    }
    if (!d) d = ".";
    base = app->doc.path ? yamd_file_base_name(app->doc.path) : YAMD_T("Untitled.md");
    snprintf(name, sizeof name, "%s", base);
    dot = strrchr(name, '.');
    if (dot && dot != name) *dot = '\0';
    ext = app->shell.export_external ? "out" : app_export_extension(&app->shell.export_work);
    if (!ext || strlen(name) + 1 + strlen(ext) + 1 > sizeof name) return 0;
    strncat(name, ".", sizeof name - strlen(name) - 1);
    strncat(name, ext, sizeof name - strlen(name) - 1);
    snprintf(app->shell.export_picker_start, sizeof app->shell.export_picker_start, "%s", d);
    snprintf(app->shell.export_picker_name, sizeof app->shell.export_picker_name, "%s", name);
    app->shell.export_picker_open = true;
    return 1;
}

/* Save As (FR-FILE-001): write to a new path and move the document there.
 * A clean save; the old file and its recovery snapshot are left/removed as
 * appropriate, and the title, identity and workspace root follow the path. */
int yamd_app_save_as(yamd_app *app, const char *path) {
    char err[256];
    char old_key[1024];

    if (!app || !path || !path[0]) {
        if (app) snprintf(app->message, sizeof app->message, "%s", YAMD_T("no file name given"));
        return 0;
    }
    old_key[0] = '\0';
    if (app->recovery_key[0]) snprintf(old_key, sizeof old_key, "%s", app->recovery_key);
    if (!yamd_file_save_as(&app->doc, path, err, sizeof err)) {
        snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
        yamd_log_write(YAMD_LOG_ERROR, "%s", err);
        return 0;
    }
    app_record_saved_version(app, &app->doc);
    if (app->snapshot_active && app->recovery_dir[0])
        app_snapshot_remove(app, app->recovery_dir, old_key);
    app->snapshot_active = 0;
    app->snapshot_armed = 0;
    app->autosave_armed = 0;
    app->recovered = 0;
    app->message[0] = '\0';
    yamd_app_title(app);
    return 1;
}

/* ---- in-document find / replace (docs/03 §3.9.8) ---- */


static void app_find_select_match(yamd_app *app, int index) {
    yamd_shell *sh = &app->shell;
    size_t s, e;
    if (index < 0 || index >= sh->find_match_count || !sh->find_matches) {
        sh->find_match_index = -1;
        return;
    }
    sh->find_match_index = index;
    s = sh->find_matches[index].start;
    e = sh->find_matches[index].end;
    if (s > app->doc.len) s = app->doc.len;
    if (e > app->doc.len) e = app->doc.len;
    if (e < s) e = s;
    app->doc.anchor = s;
    app->doc.caret = e;
    if (sh->render) yamd_doc_view_reveal(&sh->view);
    else yamd_editor_reveal(&sh->editor);
}

void yamd_app_find_refresh(yamd_app *app, int mode) {
    yamd_shell *sh;
    int n, idx = -1, old_idx;
    if (!app) return;
    sh = &app->shell;
    old_idx = sh->find_match_index;
    free(sh->find_matches);
    sh->find_matches = NULL;
    if (sh->find_regex && sh->find_query[0]) {
        char rerr[128];
        yamd_regex *re = yamd_regex_compile(sh->find_query, sh->find_case_sensitive,
                                            rerr, sizeof rerr);
        if (!re) {
            sh->find_regex_error = 1;
            n = 0;
        } else {
            sh->find_regex_error = 0;
            n = yamd_regex_find(re, yamd_doc_text(&app->doc), app->doc.len,
                                sh->find_whole_word, &sh->find_matches);
            yamd_regex_free(re);
            if (n < 0) n = 0;
        }
    } else {
        sh->find_regex_error = 0;
        n = yamd_search_text_find(yamd_doc_text(&app->doc), app->doc.len, sh->find_query,
                                  sh->find_case_sensitive, sh->find_whole_word,
                                  &sh->find_matches);
        if (n < 0) n = 0;
    }
    if (!sh->find_matches) n = 0;
    sh->find_match_count = n > 0 ? n : 0;
    sh->find_count_dirty = 0;
    sh->find_last_rev = app->doc.revision;
    if (sh->find_match_count <= 0) {
        sh->find_match_index = -1;
        sh->view.match_count = 0;
        sh->view.match_spans = NULL;
        return;
    }
    sh->view.match_spans = sh->find_matches;
    sh->view.match_count = sh->find_open ? (size_t)sh->find_match_count : 0;
    switch (mode) {
    case 1:
        app_find_select_match(app, 0);
        return;
    case 2:
        if (old_idx >= 0 && old_idx < sh->find_match_count) {
            idx = (old_idx + 1) % sh->find_match_count;
        } else {
            int i;
            for (i = 0; i < sh->find_match_count; i++)
                if (sh->find_matches[i].start >= app->doc.caret) { idx = i; break; }
            if (idx < 0) idx = 0;
        }
        app_find_select_match(app, idx);
        return;
    case 3:
        if (old_idx > 0)
            idx = old_idx - 1;
        else if (old_idx == 0)
            idx = sh->find_match_count - 1;
        else {
            int i;
            for (i = sh->find_match_count - 1; i >= 0; i--)
                if (sh->find_matches[i].end <= app->doc.caret) { idx = i; break; }
            if (idx < 0) idx = sh->find_match_count - 1;
        }
        app_find_select_match(app, idx);
        return;
    default:
        if (old_idx < 0) {
            int i;
            idx = 0;
            for (i = 0; i < sh->find_match_count; i++) {
                if (sh->find_matches[i].start >= app->doc.caret) { idx = i; break; }
            }
            sh->find_match_index = idx;
        } else {
            sh->find_match_index = old_idx >= sh->find_match_count ? sh->find_match_count - 1 : old_idx;
        }
        return;
    }
}

static int app_find_open_modal_blocked(yamd_app *app) {
    return yamd_shell_modal_open(&app->shell) || app->shell.open_picker_open ||
           app->shell.save_as_picker_open || app->shell.export_picker_open ||
           app->shell.cache_picker_open;
}

static void app_find_prefill_selection(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    size_t s, e;
    if (sh->find_query[0]) return;
    if (yamd_doc_selection(&app->doc, &s, &e) && e > s && e - s < sizeof sh->find_query) {
        memcpy(sh->find_query, yamd_doc_text(&app->doc) + s, e - s);
        sh->find_query[e - s] = '\0';
    }
}

/* Expands a regex replacement for [s, e) into a reusable growable buffer and
 * replaces that span. Returns 1 when the document was changed. */
static int app_regex_replace_span(yamd_app *app, yamd_regex *re, size_t s, size_t e,
                                  char **buf, size_t *cap) {
    size_t need;
    char *grown;
    int needed = yamd_regex_expand_at(re, yamd_doc_text(&app->doc), app->doc.len, s,
                                      app->shell.find_whole_word,
                                      app->shell.find_replacement, NULL, 0);
    if (needed < 0) return 0;
    need = (size_t)needed;
    if (need + 1 > *cap) {
        size_t ncap = need + 64;
        grown = (char *)malloc(ncap);
        if (!grown) return 0;
        free(*buf);
        *buf = grown;
        *cap = ncap;
    }
    {
        int wlen = yamd_regex_expand_at(re, yamd_doc_text(&app->doc), app->doc.len, s,
                                        app->shell.find_whole_word,
                                        app->shell.find_replacement, *buf, *cap);
        if (wlen < 0) return 0;
        return yamd_doc_replace(&app->doc, s, e, *buf, (size_t)wlen);
    }
}

static yamd_regex *app_find_compile_regex(yamd_app *app) {
    char rerr[128];
    yamd_regex *re = yamd_regex_compile(app->shell.find_query,
                                        app->shell.find_case_sensitive,
                                        rerr, sizeof rerr);
    if (!re) app->shell.find_regex_error = 1;
    return re;
}

static void app_find_replace_one(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    size_t start, end, rlen;
    int i, pick = 0, replaced = 0;
    if (yamd_doc_readonly(&app->doc)) {
        snprintf(app->message, sizeof app->message, "%s",
                 YAMD_T("Read-only mode: this command is unavailable"));
        return;
    }
    if (!sh->find_query[0] || sh->find_match_index < 0 ||
        sh->find_match_index >= sh->find_match_count || !sh->find_matches)
        return;
    start = sh->find_matches[sh->find_match_index].start;
    end = sh->find_matches[sh->find_match_index].end;
    if (sh->find_regex) {
        yamd_regex *re = app_find_compile_regex(app);
        if (re) {
            char *buf = NULL;
            size_t cap = 0;
            replaced = app_regex_replace_span(app, re, start, end, &buf, &cap);
            free(buf);
            yamd_regex_free(re);
        }
        if (!replaced) return;
    } else {
        rlen = strlen(sh->find_replacement);
        if (!yamd_doc_replace(&app->doc, start, end, sh->find_replacement, rlen)) return;
    }
    yamd_app_title(app);
    yamd_app_find_refresh(app, 0);
    if (sh->find_match_count > 0) {
        for (i = 0; i < sh->find_match_count; i++) {
            if (sh->find_matches[i].start >= start) { pick = i; break; }
        }
        app_find_select_match(app, pick);
    }
    sh->find_focus_pending = 1;
}

static void app_find_replace_all(yamd_app *app) {
    yamd_shell *sh = &app->shell;
    size_t rlen;
    int i, done = 0;
    if (yamd_doc_readonly(&app->doc)) {
        snprintf(app->message, sizeof app->message, "%s",
                 YAMD_T("Read-only mode: this command is unavailable"));
        return;
    }
    if (!sh->find_query[0] || sh->find_match_count <= 0 || !sh->find_matches) return;
    if (sh->find_regex) {
        yamd_regex *re = app_find_compile_regex(app);
        char *buf = NULL;
        size_t cap = 0;
        if (!re) return;
        /* Back to front over the snapshot's spans inside one transaction, so
         * offsets never shift and expanded captures never re-match. */
        yamd_doc_begin_transaction(&app->doc);
        for (i = sh->find_match_count - 1; i >= 0; i--) {
            if (app_regex_replace_span(app, re, sh->find_matches[i].start,
                                       sh->find_matches[i].end, &buf, &cap))
                done++;
        }
        yamd_doc_end_transaction(&app->doc);
        free(buf);
        yamd_regex_free(re);
        yamd_app_title(app);
    } else {
        rlen = strlen(sh->find_replacement);
        yamd_doc_begin_transaction(&app->doc);
        for (i = sh->find_match_count - 1; i >= 0; i--) {
            if (yamd_doc_replace(&app->doc, sh->find_matches[i].start, sh->find_matches[i].end,
                                 sh->find_replacement, rlen))
                done++;
        }
        yamd_doc_end_transaction(&app->doc);
    }
    yamd_app_find_refresh(app, 0);
    if (sh->find_match_count > 0) app_find_select_match(app, 0);
    snprintf(app->message, sizeof app->message, YAMD_T("Replaced %d"), done);
    sh->find_focus_pending = 1;
}

/* FR-WYS-024 (plan D7): commands that keep an active multi-cursor set. Every
 * other command folds to the primary cursor first so it runs once. Undo/redo
 * and the clipboard family keep the set; pure view/panel switches never edit
 * the text and must not drop the user's cursors. Select-all collapses in the
 * document itself. Commands added by later steps (quick switch, command
 * palette) join this switch when they arrive. */
int yamd_app_command_preserves_multi(yamd_command cmd) {
    switch (cmd) {
    case YAMD_CMD_NONE:
    case YAMD_CMD_SAVE:
    case YAMD_CMD_UNDO:
    case YAMD_CMD_REDO:
    case YAMD_CMD_COPY:
    case YAMD_CMD_CUT:
    case YAMD_CMD_PASTE:
    case YAMD_CMD_PASTE_PLAIN:
    case YAMD_CMD_SIDEBAR_TOGGLE:
    case YAMD_CMD_SIDEBAR_OUTLINE:
    case YAMD_CMD_SIDEBAR_FILES:
    case YAMD_CMD_SIDEBAR_TREE:
    case YAMD_CMD_SIDEBAR_SEARCH:
    case YAMD_CMD_SIDEBAR_BACKLINKS:
    case YAMD_CMD_TOGGLE_DARK:
    case YAMD_CMD_TOGGLE_REMOTE_IMAGES:
    case YAMD_CMD_DOC_REMOTE_IMAGES:
    case YAMD_CMD_ZOOM_RESET:
    case YAMD_CMD_ZOOM_IN:
    case YAMD_CMD_ZOOM_OUT:
    case YAMD_CMD_FULLSCREEN:
    case YAMD_CMD_ALWAYS_ON_TOP:
    case YAMD_CMD_SOURCE_MODE:
    case YAMD_CMD_QUICK_OPEN:
    case YAMD_CMD_PREFERENCES:
    case YAMD_CMD_COMMAND_PALETTE:
        return 1;
    default:
        return 0;
    }
}

int yamd_app_command(yamd_app *app, yamd_shell_command cmd) {
    char err[256];
    app->message[0] = '\0';
    if (cmd != YAMD_CMD_BOLD) app->doc.pending_bold = 0;
    if (yamd_doc_readonly(&app->doc) && yamd_cmd_modifies(cmd)) {
        snprintf(app->message, sizeof app->message,
                 "%s", YAMD_T("Read-only mode: this command is unavailable"));
        return 0;
    }
    if (app->doc.cursors.count > 1 && !yamd_app_command_preserves_multi(cmd))
        collapse_cursors_to_main(&app->doc);
    switch (cmd) {
    case YAMD_CMD_NONE:
        return 1;
    case YAMD_CMD_OPEN:
    case YAMD_CMD_SAVE_AS: {
        char dir[1024];
        const char *d = NULL;
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.quick_open_open || app->shell.about_open || app->shell.update_open || app->shell.preferences_open)
            return 0;
        if (cmd == YAMD_CMD_OPEN) {
            dir[0] = '\0';
            if (app->doc.path && app->doc.path[0]) {
                if (yamd_workspace_root_from_document(app->doc.path, dir, sizeof dir))
                    d = dir;
            } else if (app->workspace.root[0]) {
                snprintf(dir, sizeof dir, "%s", app->workspace.root);
                d = dir;
            }
            if (!d) d = ".";
            snprintf(app->shell.open_picker_start, sizeof app->shell.open_picker_start,
                     "%s", d);
            app->shell.open_picker_open = true;
        } else {
            app_open_save_as_dialog(app);
        }
        return 1;
    }
    case YAMD_CMD_EXPORT:
    case YAMD_CMD_EXPORT_VISIBLE: {
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.quick_open_open || app->shell.about_open || app->shell.update_open || app->shell.preferences_open ||
            app->shell.export_dialog_open || app->shell.export_picker_open)
            return 0;
        if (app->export_job) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("An export is already running"));
            return 0;
        }
        app_export_effective(app, &app->settings.export_opts, &app->shell.export_work);
        if (app->shell.export_work.format < 0 ||
            app->shell.export_work.format >= YAMD_EXPORT_FORMAT_COUNT)
            app->shell.export_work.format = YAMD_EXPORT_HTML;
        if (!yamd_export_menu_is_shown(&app->settings.export_menu,
                                       app->shell.export_work.format)) {
            /* The last used format was removed from the export menu: start on
             * the first shown item instead so the dialog has a visible pick. */
            int fi;
            for (fi = 0; fi < YAMD_EXPORT_FORMAT_COUNT; fi++) {
                int cand = app->settings.export_menu.order[fi];
                if (yamd_export_menu_is_shown(&app->settings.export_menu, cand)) {
                    app->shell.export_work.format = cand;
                    break;
                }
            }
        }
        app->shell.export_visible = cmd == YAMD_CMD_EXPORT_VISIBLE ? 1 : 0;
        app->shell.export_body_format = -1;
        app->shell.export_dialog_open = true;
        return 1;
    }
    case YAMD_CMD_EXPORT_LAST: {
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.quick_open_open || app->shell.about_open || app->shell.update_open || app->shell.preferences_open ||
            app->shell.export_dialog_open || app->shell.export_picker_open)
            return 0;
        if (app->shell.export_visible) app->shell.export_visible = 0;
        return app_export_last_start(app);
    }
    case YAMD_CMD_REOPEN_CLOSED: {
        char path[1024];
        if (app->closed_count <= 0) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("no recently closed files"));
            return 0;
        }
        snprintf(path, sizeof path, "%s", app->closed_paths[app->closed_count - 1]);
        app->closed_count--;
        if (!yamd_app_open(app, path)) {
            app_record_closed(app, path);
            return 0;
        }
        return 1;
    }
    case YAMD_CMD_COMMAND_PALETTE:
        /* FR-CMD-003: the command palette is a modal dialog owned by the
         * shell. Calling it again focuses its input; any other modal blocks it. */
        if (app->shell.palette_open) {
            app->shell.palette_focus = 1;
            return 1;
        }
        if (yamd_shell_modal_open(&app->shell)) return 0;
        app->shell.palette_open = true;
        app->shell.palette_query[0] = '\0';
        app->shell.palette_selected = 0;
        app->shell.palette_count = 0;
        app->shell.palette_focus = 1;
        return 1;
    case YAMD_CMD_QUICK_OPEN:
        /* The shell owns the dialog; opening resets the query and asks it to
         * focus the field and rebuild the file index on the next frame. */
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.about_open || app->shell.update_open || app->shell.preferences_open ||
            app->shell.palette_open)
            return 0;
        app->shell.quick_open_open = true;
        app->shell.quick_open_query[0] = '\0';
        app->shell.quick_open_selected = 0;
        app->shell.quick_open_match_count = 0;
        app->shell.quick_open_focus = 1;
        app->shell.quick_open_built = 0;
        return 1;
    case YAMD_CMD_READ_ONLY:
        if (app->doc.file_readonly && !app->doc.readonly_user) {
            snprintf(app->message, sizeof app->message, "%s", YAMD_T("The file is read-only"));
            return 0;
        }
        app->doc.readonly_user = !app->doc.readonly_user;
        snprintf(app->message, sizeof app->message, YAMD_T("Read-only mode %s"),
                 app->doc.readonly_user ? YAMD_T("on") : YAMD_T("off"));
        return 1;
    case YAMD_CMD_NEW_WINDOW:
        return yamd_app_open_in_new_window(app, NULL);
    case YAMD_CMD_NEW:
    case YAMD_CMD_NEW_TAB:
        /* A fresh untitled tab beside the open ones (docs/03 §3.3: New and
         * New tab; closing tabs asks about unsaved changes, creating one never
         * discards another). */
        return yamd_app_open(app, NULL);
    case YAMD_CMD_UNDO:
        if (yamd_doc_undo(&app->doc)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_REDO:
        if (yamd_doc_redo(&app->doc)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_SAVE: {
        int changed = 0;
        int check;
        if (!app->doc.path) return yamd_app_command(app, YAMD_CMD_SAVE_AS);
        check = yamd_file_check_external(&app->doc, &changed);
        if (check == 0 && changed) {
            if (!app->doc.modified) {
                /* No edits of ours to risk: reload the external version instead
                 * of writing the stale buffer over it (docs/03 §3.9.10). */
                if (!yamd_file_reload(&app->doc, err, sizeof err)) {
                    snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
                    yamd_log_write(YAMD_LOG_ERROR, "%s", err);
                    return 0;
                }
                app_recovery_clear(app, 1);
                app->recovered = 0;
                snprintf(app->message, sizeof app->message, YAMD_T("File changed on disk; reloaded %s"),
                         yamd_file_base_name(app->doc.path));
                yamd_log_write(YAMD_LOG_WARN, "%s", app->message);
                yamd_app_title(app);
                return 1;
            }
            /* Unsaved edits and a changed file: ask before touching the disk. */
            app->shell.conflict_open = true;
            app->shell.conflict_choice = YAMD_CONFLICT_NONE;
            snprintf(app->message, sizeof app->message,
                     "%s", YAMD_T("The file changed on disk. Choose how to save your edits."));
            return 0;
        }
        if (app->doc.len >= YAMD_BG_SAVE_MIN_BYTES) {
            /* Large documents (NFR-PERF-033): encode on the UI thread, write
             * and fsync on the background writer; the result is applied when
             * the next frame polls it (or yamd_app_flush_save_writes). */
            char *payload = NULL;
            size_t payload_len = 0;
            if (app->save_pending.active) (void)yamd_app_flush_save_writes(app);
            if (!yamd_file_prepare_payload(&app->doc, &payload, &payload_len, err, sizeof err)) {
                snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
                yamd_log_write(YAMD_LOG_ERROR, "%s", err);
                return 0;
            }
            if (!app->save_writer) app->save_writer = yamd_save_writer_new();
            if (app->save_writer) {
                if (!yamd_save_writer_submit(app->save_writer, app->doc.path, payload,
                                             payload_len, err, sizeof err)) {
                    free(payload);
                    snprintf(app->message, sizeof app->message, YAMD_T("%s"),
                             err[0] ? err : YAMD_T("cannot start the save"));
                    yamd_log_write(YAMD_LOG_ERROR, "%s", app->message);
                    return 0;
                }
                app->save_pending.active = 1;
                app->save_pending.tab_id = app->tabs[app->active_tab].id;
                app->save_pending.revision = app->doc.revision;
                snprintf(app->save_pending.path, sizeof app->save_pending.path, "%s",
                         app->doc.path);
                snprintf(app->message, sizeof app->message, YAMD_T("Saving %s"),
                         yamd_file_base_name(app->doc.path));
                return 1;
            }
            /* No worker thread: fall through to the synchronous save. */
            free(payload);
        }
        if (!yamd_file_save(&app->doc, err, sizeof err)) {
            snprintf(app->message, sizeof app->message, YAMD_T("%s"), err);
            yamd_log_write(YAMD_LOG_ERROR, "%s", err);
            return 0;
        }
        app_record_saved_version(app, &app->doc);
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
        return clipboard_paste(app, 0);
    case YAMD_CMD_PASTE_PLAIN:
        return clipboard_paste(app, 1);
    case YAMD_CMD_COPY_MARKDOWN:
        return clipboard_copy_as(app, 0);
    case YAMD_CMD_COPY_HTML:
        return clipboard_copy_as(app, 1);
    case YAMD_CMD_COPY_UNSTYLED:
        return clipboard_copy_as(app, 2);
    case YAMD_CMD_COPY_PLAIN:
        return clipboard_copy_as(app, 3);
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
    case YAMD_CMD_IMAGE:
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.quick_open_open || app->shell.palette_open ||
            app->shell.fs_prompt_open ||
            app->shell.table_dialog_open || app->shell.table_count_dialog_open ||
            app->shell.upload_confirm_open || app->shell.link_confirm_open || app->shell.external_confirm_open ||
            app->shell.image_picker_open || app->shell.image_ops_open ||
            app->shell.image_ops_folder_picker_open || app->shell.upload_settings_open ||
            app->shell.upload_result_open || app->shell.about_open || app->shell.update_open || app->shell.preferences_open)
            return 0;
        return app_open_image_picker(app);
    case YAMD_CMD_IMAGE_OPS: {
        char root[1024], folder[1024];
        yamd_settings eff;
        const char *text;
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.quick_open_open || app->shell.fs_prompt_open ||
            app->shell.table_dialog_open || app->shell.table_count_dialog_open ||
            app->shell.upload_confirm_open || app->shell.link_confirm_open || app->shell.external_confirm_open ||
            app->shell.image_picker_open || app->shell.image_ops_open ||
            app->shell.image_ops_folder_picker_open || app->shell.upload_settings_open ||
            app->shell.upload_result_open || app->shell.about_open || app->shell.update_open || app->shell.preferences_open)
            return 0;
        root[0] = '\0';
        text = yamd_doc_text(&app->doc);
        if (text && app->doc.len)
            (void)yamd_image_root_url(text, app->doc.len, root, sizeof root);
        app_image_settings_for_doc(app, &eff);
        if (!yamd_image_target_folder(app->doc.path, &eff, folder, sizeof folder))
            folder[0] = '\0';
        app->shell.image_ops_open = true;
        app->shell.image_ops_rule = eff.image_insert_rule;
        snprintf(app->shell.image_ops_root, sizeof app->shell.image_ops_root, "%s", root);
        snprintf(app->shell.image_ops_folder, sizeof app->shell.image_ops_folder, "%s", folder);
        app->shell.image_op_pending = 0;
        app->shell.image_op = YAMD_IMAGE_OP_NONE;
        return 1;
    }
    case YAMD_CMD_UPLOAD_IMAGES:
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.quick_open_open || app->shell.fs_prompt_open ||
            app->shell.table_dialog_open || app->shell.table_count_dialog_open ||
            app->shell.upload_confirm_open || app->shell.link_confirm_open || app->shell.external_confirm_open ||
            app->shell.image_picker_open || app->shell.image_ops_open ||
            app->shell.image_ops_folder_picker_open || app->shell.upload_settings_open ||
            app->shell.upload_result_open || app->shell.about_open || app->shell.update_open || app->shell.preferences_open)
            return 0;
        return yamd_app_upload_images(app);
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
    case YAMD_CMD_CODE_BLOCK: {
        const char *lang = app->settings.code_default_language[0]
                               ? app->settings.code_default_language
                               : app->settings.code_last_language;
        if (yamd_edit_insert_code_block(&app->doc, lang)) {
            yamd_app_title(app);
            return 1;
        }
        snprintf(app->message, sizeof app->message,
                 "%s", YAMD_T("Cannot insert a code block at this position"));
        return 0;
    }
    case YAMD_CMD_TABLE:
        /* The shell owns the size dialog; confirming it inserts the table's
         * source at the caret on the next frame (FR-TBL-001). */
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.quick_open_open || app->shell.fs_prompt_open ||
            app->shell.table_dialog_open || app->shell.table_count_dialog_open ||
            app->shell.about_open || app->shell.update_open || app->shell.preferences_open)
            return 0;
        app->shell.table_dialog_open = true;
        app->shell.table_dialog_focus = 1;
        app->shell.table_rows = 3;
        app->shell.table_cols = 3;
        app->shell.table_insert_pending = 0;
        return 1;
    case YAMD_CMD_TABLE_INSERT_ROW:
    case YAMD_CMD_TABLE_DELETE_ROW:
    case YAMD_CMD_TABLE_INSERT_COL:
    case YAMD_CMD_TABLE_DELETE_COL:
    case YAMD_CMD_TABLE_MOVE_ROW_UP:
    case YAMD_CMD_TABLE_MOVE_ROW_DOWN: {
        int changed = 0;
        if (cmd == YAMD_CMD_TABLE_INSERT_ROW) changed = yamd_edit_table_insert_row(&app->doc, 0);
        else if (cmd == YAMD_CMD_TABLE_DELETE_ROW) changed = yamd_edit_table_delete_row(&app->doc);
        else if (cmd == YAMD_CMD_TABLE_INSERT_COL)
            changed = yamd_edit_table_insert_col(&app->doc, 1);
        else if (cmd == YAMD_CMD_TABLE_DELETE_COL)
            changed = yamd_edit_table_delete_col(&app->doc);
        else if (cmd == YAMD_CMD_TABLE_MOVE_ROW_UP)
            changed = yamd_edit_table_move_row(&app->doc, -1);
        else
            changed = yamd_edit_table_move_row(&app->doc, 1);
        if (changed) {
            yamd_app_title(app);
            return 1;
        }
        snprintf(app->message, sizeof app->message,
                 "%s", YAMD_T("Table editing needs the caret in a table row or column that can change"));
        return 0;
    }
    case YAMD_CMD_TOGGLE_DARK:
        app->shell.dark = !app->shell.dark;
        app->settings.dark_mode = app->shell.dark ? 1 : 0;
        if (app->settings_path[0] &&
            !yamd_settings_save(&app->settings, app->settings_path)) {
            snprintf(app->message, sizeof app->message, YAMD_T("cannot write %.230s"), app->settings_path);
            return 0;
        }
        return 1;
    case YAMD_CMD_TOGGLE_REMOTE_IMAGES:
        app->settings.remote_images = !app->settings.remote_images;
        yamd_doc_view_set_remote_images(&app->shell.view, yamd_app_remote_images_active(app));
        if (!yamd_settings_save(&app->settings, app->settings_path)) {
            snprintf(app->message, sizeof app->message, YAMD_T("cannot write %.230s"), app->settings_path);
            return 0;
        }
        return 1;
    case YAMD_CMD_DOC_REMOTE_IMAGES:
        app->doc.remote_images_mode = yamd_app_remote_images_active(app) ? 0 : 1;
        yamd_doc_view_set_remote_images(&app->shell.view, yamd_app_remote_images_active(app));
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
            snprintf(app->message, sizeof app->message, YAMD_T("cannot write %.230s"), app->settings_path);
            return 0;
        }
        return 1;
    case YAMD_CMD_SOURCE_MODE:
        /* The same canvas, two ways of drawing it: the Markdown source as
         * plain text, or the document laid out and painted. */
        app->shell.render = !app->shell.render;
        return 1;
    case YAMD_CMD_FOCUS_MODE:
        if (app_find_open_modal_blocked(app)) return 0;
        app->shell.view.focus_mode = !app->shell.view.focus_mode;
        return 1;
    case YAMD_CMD_TYPEWRITER_MODE:
        if (app_find_open_modal_blocked(app)) return 0;
        app->shell.view.typewriter = !app->shell.view.typewriter;
        app->shell.view.tw_active = 0;
        return 1;
    case YAMD_CMD_TYPEWRITER_STRICT:
        if (app_find_open_modal_blocked(app)) return 0;
        app->shell.view.typewriter_strict = !app->shell.view.typewriter_strict;
        app->shell.view.tw_active = 0;
        return 1;
    case YAMD_CMD_SIDEBAR_TOGGLE:
        app->sidebar.visible = !app->sidebar.visible;
        return 1;
    case YAMD_CMD_SIDEBAR_OUTLINE:
    case YAMD_CMD_SIDEBAR_FILES:
    case YAMD_CMD_SIDEBAR_TREE:
    case YAMD_CMD_SIDEBAR_SEARCH:
    case YAMD_CMD_SIDEBAR_BACKLINKS:
        app->sidebar.visible = 1;
        app->sidebar.panel = cmd == YAMD_CMD_SIDEBAR_OUTLINE ? YAMD_SIDEBAR_OUTLINE
                              : cmd == YAMD_CMD_SIDEBAR_FILES ? YAMD_SIDEBAR_FILES
                              : cmd == YAMD_CMD_SIDEBAR_TREE ? YAMD_SIDEBAR_TREE
                              : cmd == YAMD_CMD_SIDEBAR_SEARCH ? YAMD_SIDEBAR_SEARCH
                                                              : YAMD_SIDEBAR_BACKLINKS;
        return 1;
    case YAMD_CMD_FIND:
        if (app_find_open_modal_blocked(app)) return 0;
        if (!app->shell.find_open) {
            app_find_prefill_selection(app);
            app->shell.find_open = true;
            app->shell.find_replace_mode = 0;
        }
        app->shell.find_focus_pending = 1;
        yamd_app_find_refresh(app, 1);
        return 1;
    case YAMD_CMD_REPLACE:
        if (app_find_open_modal_blocked(app)) return 0;
        if (!app->shell.find_open) {
            app->shell.find_open = true;
            app_find_prefill_selection(app);
        }
        app->shell.find_replace_mode = 1;
        app->shell.find_focus_pending = 1;
        yamd_app_find_refresh(app, 1);
        return 1;
    case YAMD_CMD_FIND_NEXT:
    case YAMD_CMD_FIND_PREV:
        if (app_find_open_modal_blocked(app)) return 0;
        if (!app->shell.find_open) {
            app_find_prefill_selection(app);
            app->shell.find_open = true;
            app->shell.find_focus_pending = 1;
            yamd_app_find_refresh(app, 1);
            return 1;
        }
        yamd_app_find_refresh(app, cmd == YAMD_CMD_FIND_NEXT ? 2 : 3);
        return 1;
    case YAMD_CMD_PREFERENCES:
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.quick_open_open || app->shell.fs_prompt_open ||
            app->shell.table_dialog_open || app->shell.table_count_dialog_open ||
            app->shell.upload_confirm_open || app->shell.link_confirm_open || app->shell.external_confirm_open || app->shell.image_picker_open ||
            app->shell.image_ops_open || app->shell.image_ops_folder_picker_open ||
            app->shell.upload_settings_open || app->shell.upload_result_open ||
            app->shell.about_open || app->shell.update_open || app->shell.preferences_open)
            return 0;
        app->shell.preferences_page = YAMD_PREF_PAGE_GENERAL;
        app->shell.preferences_save_page = YAMD_PREF_PAGE_GENERAL;
        app->shell.preferences_body_page = -1;
        app->shell.preferences_keymap = app->shell.keymap;
        app->shell.preferences_restore_session = app->settings.restore_session != 0;
        app->shell.preferences_auto_update = app->settings.auto_update != 0;
        snprintf(app->shell.preferences_language, sizeof app->shell.preferences_language, "%s",
                 app->settings.ui_language);
        app->shell.preferences_dark = app->shell.dark != 0;
        app->shell.preferences_font_size = (double)app->settings.font_size;
        if (app->shell.preferences_font_size < (double)YAMD_FONT_SIZE_MIN ||
            app->shell.preferences_font_size > (double)YAMD_FONT_SIZE_MAX)
            app->shell.preferences_font_size = (double)YAMD_FONT_SIZE_DEFAULT;
        app->shell.preferences_content_width = (double)app->settings.content_width;
        if (app->shell.preferences_content_width < (double)YAMD_CONTENT_WIDTH_MIN ||
            app->shell.preferences_content_width > (double)YAMD_CONTENT_WIDTH_MAX)
            app->shell.preferences_content_width = (double)YAMD_CONTENT_WIDTH_DEFAULT;
        snprintf(app->shell.preferences_font_family,
                 sizeof app->shell.preferences_font_family, "%s", app->settings.font_family);
        app->shell.preferences_show_status_bar = app->settings.show_status_bar != 0;
        snprintf(app->shell.preferences_light_theme, sizeof app->shell.preferences_light_theme,
                 "%s", app->settings.light_theme);
        snprintf(app->shell.preferences_dark_theme, sizeof app->shell.preferences_dark_theme,
                 "%s", app->settings.dark_theme);
        memset(app->shell.preferences_theme_custom_ui, 0,
               sizeof app->shell.preferences_theme_custom_ui);
        app->shell.preferences_default_eol = app->settings.default_eol;
        if (app->shell.preferences_default_eol < YAMD_DEFAULT_EOL_LF ||
            app->shell.preferences_default_eol > YAMD_DEFAULT_EOL_CR)
            app->shell.preferences_default_eol = YAMD_DEFAULT_EOL_LF;
        app->shell.preferences_auto_pair_brackets = app->settings.auto_pair_brackets != 0;
        app->shell.preferences_auto_pair_markdown = app->settings.auto_pair_markdown != 0;
        app->shell.preferences_smart_quotes = app->settings.smart_quotes != 0;
        app->shell.preferences_smart_dashes = app->settings.smart_dashes != 0;
        app->shell.preferences_code_highlight = app->settings.code_highlight != 0;
        app->shell.preferences_markdown_strict = app->settings.markdown_strict != 0;
        app->shell.preferences_code_line_numbers = app->settings.code_line_numbers != 0;
        app->shell.preferences_code_wrap = app->settings.code_wrap != 0;
        app->shell.preferences_spell_check = app->settings.spell_check != 0;
        snprintf(app->shell.preferences_spell_dictionary,
                 sizeof app->shell.preferences_spell_dictionary, "%s",
                 app->settings.spell_dictionary);
        snprintf(app->shell.preferences_code_default_language,
                 sizeof app->shell.preferences_code_default_language, "%s",
                 app->settings.code_default_language);
        app->shell.preferences_autosave_interval = (double)app->settings.auto_save_interval;
        app->shell.preferences_remote_images = app->settings.remote_images != 0;
        app->shell.preferences_global_rule = app->settings.image_insert_rule;
        snprintf(app->shell.preferences_global_folder,
                 sizeof app->shell.preferences_global_folder, "%s",
                 app->settings.image_folder);
        app->shell.preferences_global_relative = app->settings.image_path_relative != 0;
        app->shell.preferences_global_dot_prefix = app->settings.image_path_dot_prefix != 0;
        {
            const char *text = yamd_doc_text(&app->doc);
            yamd_image_doc_settings ov;
            int has_ov;
            yamd_image_doc_settings_read(text ? text : "", text ? app->doc.len : 0, &ov);
            has_ov = ov.rule_set || ov.folder_set || ov.relative_set || ov.dot_prefix_set;
            app->shell.preferences_doc_rule =
                ov.rule_set ? ov.rule : app->settings.image_insert_rule;
            snprintf(app->shell.preferences_doc_folder,
                     sizeof app->shell.preferences_doc_folder, "%s",
                     ov.folder_set ? ov.folder : app->settings.image_folder);
            app->shell.preferences_doc_relative =
                (ov.relative_set ? ov.relative : app->settings.image_path_relative) != 0;
            app->shell.preferences_doc_dot_prefix =
                (ov.dot_prefix_set ? ov.dot_prefix : app->settings.image_path_dot_prefix) != 0;
            app->shell.preferences_scope = has_ov ? 1 : 0;
            if (app->shell.preferences_scope == 1) {
                app->shell.preferences_rule = app->shell.preferences_doc_rule;
                snprintf(app->shell.preferences_folder, sizeof app->shell.preferences_folder,
                         "%s", app->shell.preferences_doc_folder);
                app->shell.preferences_relative = app->shell.preferences_doc_relative;
                app->shell.preferences_dot_prefix = app->shell.preferences_doc_dot_prefix;
            } else {
                app->shell.preferences_rule = app->shell.preferences_global_rule;
                snprintf(app->shell.preferences_folder, sizeof app->shell.preferences_folder,
                         "%s", app->shell.preferences_global_folder);
                app->shell.preferences_relative = app->shell.preferences_global_relative;
                app->shell.preferences_dot_prefix = app->shell.preferences_global_dot_prefix;
            }
        }
        app->shell.preferences_upload_preset = app->settings.image_upload_preset;
        if (app->shell.preferences_upload_preset < 0 ||
            app->shell.preferences_upload_preset >= YAMD_UPLOAD_PRESET_COUNT)
            app->shell.preferences_upload_preset = YAMD_UPLOAD_PRESET_CUSTOM;
        snprintf(app->shell.preferences_upload_command,
                 sizeof app->shell.preferences_upload_command, "%s",
                 app->settings.image_upload_command);
        snprintf(app->shell.preferences_export_dir, sizeof app->shell.preferences_export_dir,
                 "%s", app->settings.export_dir);
        snprintf(app->shell.preferences_export_command,
                 sizeof app->shell.preferences_export_command, "%s",
                 app->settings.export_command);
        app->shell.preferences_export_menu = app->settings.export_menu;
        yamd_export_menu_normalize(&app->shell.preferences_export_menu);
        app->shell.preferences_save_pending = 0;
        app->shell.preferences_clear_pending = 0;
        app->shell.preferences_open = true;
        return 1;
    case YAMD_CMD_CHECK_UPDATE:
        if (yamd_shell_modal_open(&app->shell)) return 0;
        app_update_start_check(app, 1);
        return 1;
    case YAMD_CMD_DIAGRAM_BOARD: {
        size_t offset;
        int prefer_only, use_target;
        yamd_diag_board_model model;
        if (app->shell.diagram_board_open) {
            app->shell.diagram_board_target_valid = 0;
            return 1;
        }
        if (yamd_shell_modal_open(&app->shell) || app->shell.image_picker_open ||
            app->shell.export_picker_open || app->shell.open_picker_open) {
            app->shell.diagram_board_target_valid = 0;
            return 0;
        }
        use_target = app->shell.diagram_board_target_valid;
        app->shell.diagram_board_target_valid = 0;
        offset = use_target ? app->shell.diagram_board_target_offset
                            : (app->shell.context_pick_active ? app->shell.context_offset
                                                              : app->doc.caret);
        prefer_only = use_target || app->shell.context_pick_active;
        if (!yamd_diag_board_build_from_md(yamd_doc_text(&app->doc), app->doc.len,
                                           offset, 1, &model)) {
            /* Sequence and other non-flow diagrams at the caret open their
             * faithful enlarge preview instead of a one-row node board. */
            if (yamd_shell_enlarge_open_at(&app->shell, offset)) return 1;
            if (prefer_only ||
                !yamd_diag_board_build_from_md(yamd_doc_text(&app->doc), app->doc.len,
                                               offset, 0, &model)) {
                snprintf(app->message, sizeof app->message, "%s",
                         YAMD_T("No flowchart diagram to view on the board"));
                return 0;
            }
        }
        yamd_diag_board_free(&app->shell.diagram_board);
        app->shell.diagram_board = model;
        app->shell.diagram_board_view[0] = 0.0f;
        app->shell.diagram_board_view[1] = 0.0f;
        app->shell.diagram_board_view[2] = 0.0f;
        app->shell.diagram_board_allow_move = false;
        app->shell.diagram_board_fit_request = 1;
        app->shell.diagram_board_open = true;
        return 1;
    }
    case YAMD_CMD_ABOUT:
        if (app->shell.conflict_open || app->shell.close_prompt_open ||
            app->shell.quick_open_open || app->shell.fs_prompt_open ||
            app->shell.table_dialog_open || app->shell.table_count_dialog_open ||
            app->shell.upload_confirm_open || app->shell.link_confirm_open || app->shell.external_confirm_open ||
            app->shell.image_picker_open || app->shell.image_ops_open ||
            app->shell.image_ops_folder_picker_open || app->shell.upload_settings_open ||
            app->shell.upload_result_open || app->shell.update_open ||
            app->shell.preferences_open ||
            app->shell.export_dialog_open || app->shell.export_picker_open ||
            app->shell.diagram_board_open || app->shell.about_open)
            return 0;
        app->shell.about_open = true;
        return 1;
    case YAMD_CMD_UNDERLINE:
        if (yamd_format_toggle_inline(&app->doc, YAMD_FORMAT_UNDERLINE)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_QUOTE:
        if (yamd_format_quote(&app->doc)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_MATH_BLOCK:
        if (yamd_format_math_block(&app->doc)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_ORDERED_LIST:
    case YAMD_CMD_UNORDERED_LIST:
        if (yamd_format_list(&app->doc, cmd == YAMD_CMD_ORDERED_LIST)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_INDENT:
    case YAMD_CMD_OUTDENT:
        if (yamd_edit_tab_md(&app->doc, cmd == YAMD_CMD_OUTDENT, rendered_md(app)) > 0)
            yamd_app_title(app);
        return 1;
    case YAMD_CMD_HEADING_PROMOTE:
    case YAMD_CMD_HEADING_DEMOTE:
        if (yamd_format_heading_step(&app->doc, cmd == YAMD_CMD_HEADING_PROMOTE))
            yamd_app_title(app);
        return 1;
    case YAMD_CMD_CLEAR_FORMAT:
        if (yamd_format_clear_inline(&app->doc)) yamd_app_title(app);
        return 1;
    case YAMD_CMD_SELECT_LINE: {
        const char *src = yamd_doc_text(&app->doc);
        size_t len = app->doc.len, ls = app->doc.caret, le;
        {
            size_t rs = 0, re = 0;
            if (yamd_table_row_range(&app->doc, app->doc.caret, &rs, &re)) {
                app->doc.anchor = rs;
                app->doc.caret = re;
                return 1;
            }
        }
        if (ls > len) ls = len;
        while (ls > 0 && src[ls - 1] != '\n') ls--;
        le = ls;
        while (le < len && src[le] != '\n') le++;
        if (le < len) le++;
        app->doc.anchor = ls;
        app->doc.caret = le;
        return 1;
    }
    case YAMD_CMD_SELECT_WORD: {
        size_t ws = 0, we = 0;
        if (yamd_doc_word_at(&app->doc, app->doc.caret, &ws, &we)) {
            app->doc.anchor = ws;
            app->doc.caret = we;
        }
        return 1;
    }
    case YAMD_CMD_DELETE_WORD: {
        if (!yamd_doc_has_selection(&app->doc)) {
            size_t ws = 0, we = 0;
            if (!yamd_doc_word_at(&app->doc, app->doc.caret, &ws, &we)) return 1;
            app->doc.anchor = ws;
            app->doc.caret = we;
        }
        if (yamd_doc_backspace(&app->doc)) yamd_app_title(app);
        return 1;
    }
    case YAMD_CMD_SELECT_STYLE_RANGE: {
        size_t ss = 0, se = 0;
        if (yamd_table_cell_range(&app->doc, app->doc.caret, &ss, &se) ||
            yamd_format_style_range(&app->doc, &ss, &se)) {
            app->doc.anchor = ss;
            app->doc.caret = se;
        }
        return 1;
    }
    case YAMD_CMD_JUMP_TO_SELECTION:
        yamd_doc_view_reveal(&app->shell.view);
        yamd_editor_reveal(&app->shell.editor);
        return 1;
    case YAMD_CMD_ZOOM_RESET:
    case YAMD_CMD_ZOOM_IN:
    case YAMD_CMD_ZOOM_OUT: {
        double base = app->settings.font_size > 0 ? (double)app->settings.font_size
                                                  : (double)YAMD_FONT_SIZE_DEFAULT;
        double cur = yamd_doc_view_font_size(&app->shell.view);
        double next;
        if (!(cur > 0.0)) cur = base;
        if (cmd == YAMD_CMD_ZOOM_RESET) next = base;
        else if (cmd == YAMD_CMD_ZOOM_IN) next = cur + 1.0;
        else next = cur - 1.0;
        if (next < (double)YAMD_FONT_SIZE_MIN) next = (double)YAMD_FONT_SIZE_MIN;
        if (next > (double)YAMD_FONT_SIZE_MAX) next = (double)YAMD_FONT_SIZE_MAX;
        yamd_doc_view_set_font_size(&app->shell.view, next);
        return 1;
    }
    case YAMD_CMD_REVERT: {
        char rerr[256];
        if (!app->doc.path || !app->doc.path[0]) return 0;
        if (!yamd_file_reload(&app->doc, rerr, sizeof rerr)) {
            snprintf(app->message, sizeof app->message, "%s", rerr);
            return 0;
        }
        yamd_app_title(app);
        return 1;
    }
    case YAMD_CMD_FULLSCREEN:
        app->shell.fullscreen = !app->shell.fullscreen;
        yamd_ui_set_fullscreen(app->ui, app->shell.fullscreen);
        return 1;
    case YAMD_CMD_ALWAYS_ON_TOP:
        app->shell.always_on_top = !app->shell.always_on_top;
        yamd_ui_set_always_on_top(app->ui, app->shell.always_on_top);
        return 1;
    case YAMD_CMD_CODE_INDENT:
        if (yamd_edit_code_autoindent(&app->doc, 0, !yamd_doc_has_selection(&app->doc)))
            yamd_app_title(app);
        return 1;
    case YAMD_CMD_EXIT:
        return yamd_app_request_quit(app);
    default: {
        int format = yamd_cmd_export_format(cmd);
        if (format >= 0) {
            if (app->shell.conflict_open || app->shell.close_prompt_open ||
                app->shell.quick_open_open || app->shell.about_open || app->shell.update_open || app->shell.preferences_open ||
                app->shell.export_dialog_open || app->shell.export_picker_open)
                return 0;
            return app_export_format_start(app, format);
        }
        /* Commands whose behaviour belongs to a later milestone report it
         * instead of pretending to work. */
        snprintf(app->message, sizeof app->message, "%s", YAMD_T("this command arrives in a later milestone"));
        return 0;
    }
    }
}
