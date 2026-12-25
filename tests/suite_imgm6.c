/* M6 image workflows (docs/06 §6.5.7 loops 11-15 / TC-IMG-001..005): inserting
 * a picture with the configured folder/relative path, selecting and dragging a
 * corner to resize it into an <img> tag, updating references when an image
 * file is renamed, running the upload command stand-in (with the first-run
 * command-line confirmation), and showing a placeholder for a damaged file.
 *
 * The early decoder/cache cases in suite_image.c already use the ids
 * TC-IMG-001..007, so the feature loops use TC-IMG-101..105 here. */
#include "test.h"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <windows.h>
#  include <direct.h>
#  define imgm6_chdir _chdir
#  define imgm6_getcwd _getcwd
#else
#  include <arpa/inet.h>
#  include <netinet/in.h>
#  include <sys/socket.h>
#  include <time.h>
#  include <unistd.h>
#  define imgm6_chdir chdir
#  define imgm6_getcwd getcwd
#endif

#include "core/display.h"
#include "core/doc.h"
#include "core/image_md.h"
#include "core/layout.h"
#include "core/md.h"
#include "png_fixture.h"
#include "service/fileops.h"
#include "service/image.h"
#include "service/image_manage.h"
#include "service/ipic.h"
#include "service/process.h"
#include "service/settings.h"
#include "shell/app.h"
#include "shell/doc_view.h"
#include "shell/ui_cui.h"
#include "support/clock.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const yamd_box *imgm6_find_image(const yamd_box *box) {
    const yamd_box *child, *hit;
    if (!box) return NULL;
    if (box->type == YAMD_BOX_IMAGE) return box;
    for (child = box->first_child; child; child = child->next) {
        hit = imgm6_find_image(child);
        if (hit) return hit;
    }
    return NULL;
}

static const yamd_box *imgm6_view_any_image(yamd_doc_view *view) {
    int i, count = yamd_doc_view_block_count(view);
    for (i = 0; i < count; i++) {
        const yamd_box *hit = imgm6_find_image(yamd_doc_view_block_box(view, i));
        if (hit) return hit;
    }
    return NULL;
}

static int imgm6_file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static unsigned char *imgm6_read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    long size;
    unsigned char *buf;
    size_t got;
    *len = 0;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (unsigned char *)malloc((size_t)size + 1);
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
    *len = (size_t)size;
    return buf;
}

static int imgm6_write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    size_t len = strlen(text), wrote;
    if (!f) return 0;
    wrote = fwrite(text, 1, len, f);
    if (fclose(f) != 0) return 0;
    return wrote == len;
}

static unsigned char *imgm6_png_dim(int w, int h, unsigned char **filtered_out,
                                    size_t *len_out) {
    unsigned char *rows;
    size_t filtered_len = 0, len = 0;
    unsigned char *filtered, *png;
    if (w <= 0 || h <= 0) return NULL;
    rows = (unsigned char *)malloc((size_t)w * (size_t)h);
    if (!rows) return NULL;
    memset(rows, 0x80, (size_t)w * (size_t)h);
    filtered = png_fixture_filter(rows, (unsigned)w, (unsigned)h, 1, NULL, &filtered_len);
    free(rows);
    if (!filtered) return NULL;
    png = png_fixture_build((unsigned)w, (unsigned)h, 8, 0, 0, filtered, filtered_len, 0, NULL,
                            0, NULL, PNG_FIXTURE_ZIP_STORED, &len);
    if (!png) {
        free(filtered);
        return NULL;
    }
    if (filtered_out) *filtered_out = filtered;
    else free(filtered);
    *len_out = len;
    return png;
}

static unsigned char *imgm6_png(unsigned char **filtered_out, size_t *len_out) {
    return imgm6_png_dim(120, 80, filtered_out, len_out);
}

static yamd_shell_command imgm6_frame(yamd_app *app, yamd_ui *ui) {
    yamd_shell_command cmd;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

static void imgm6_frame_n(yamd_app *app, yamd_ui *ui, int n) {
    int i;
    for (i = 0; i < n; i++) imgm6_frame(app, ui);
}

static void imgm6_click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    imgm6_frame_n(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    imgm6_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    imgm6_frame_n(app, ui, 2);
}

static cui_rect imgm6_dialog_rect(yamd_ui *ui, const char *title, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, title) ^ 0xD1A106u));
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    return r;
}

/* A control inside the Image Operations dialog (title "Image Operations",
 * inner id scope "image-ops"). */
static cui_rect imgm6_panel_rect(yamd_ui *ui, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Image Operations") ^ 0xD1A106u));
    cui_push_id(ctx, "image-ops");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static void imgm6_panel_click(yamd_app *app, yamd_ui *ui, const char *id_str) {
    cui_rect r = imgm6_panel_rect(ui, id_str);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

/* A control inside the Upload Settings dialog (title "Upload Settings", inner
 * id scope "upload-settings"). */
static cui_rect imgm6_upload_rect(yamd_ui *ui, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Upload Settings") ^ 0xD1A106u));
    cui_push_id(ctx, "upload-settings");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static void imgm6_upload_click(yamd_app *app, yamd_ui *ui, const char *id_str) {
    cui_rect r = imgm6_upload_rect(ui, id_str);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

/* A control inside the Preferences dialog (title "Preferences", inner id
 * scope "preferences"); `xor_salt` selects the CUI id salt for switches and
 * checkboxes (0 for inputs, selects, tabs and buttons). */
static cui_rect imgm6_pref_rect_xor(yamd_ui *ui, const char *id_str, unsigned xor_salt) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Preferences") ^ 0xD1A106u));
    cui_push_id(ctx, "preferences");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str) ^ xor_salt);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static cui_rect imgm6_pref_rect(yamd_ui *ui, const char *id_str) {
    return imgm6_pref_rect_xor(ui, id_str, 0);
}

static void imgm6_pref_click_xor(yamd_app *app, yamd_ui *ui, const char *id_str,
                                 unsigned xor_salt) {
    cui_rect r = imgm6_pref_rect_xor(ui, id_str, xor_salt);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

static void imgm6_pref_click(yamd_app *app, yamd_ui *ui, const char *id_str) {
    imgm6_pref_click_xor(app, ui, id_str, 0);
}

/* Selects a Preferences page. The CUI tab strip hashes its item ids internally,
 * so tests drive the page through the shell field the strip writes. */
static void imgm6_pref_page(yamd_app *app, yamd_ui *ui, int page) {
    app->shell.preferences_page = page;
    imgm6_frame_n(app, ui, 2);
}

static void imgm6_pref_replace(yamd_app *app, yamd_ui *ui, const char *id_str,
                               const char *text) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    imgm6_pref_click(app, ui, id_str);
    cui_input_key(ctx, CUI_KEY_A, true, CUI_MOD_PRIMARY);
    cui_input_key(ctx, CUI_KEY_A, false, CUI_MOD_PRIMARY);
    imgm6_frame_n(app, ui, 1);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    cui_input_text(ctx, text);
    imgm6_frame_n(app, ui, 2);
}

/* A control inside the Test Upload Result dialog (title "Test Upload
 * Result", inner id scope "upload-result"). */
static cui_rect imgm6_result_rect(yamd_ui *ui, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Test Upload Result") ^ 0xD1A106u));
    cui_push_id(ctx, "upload-result");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

/* The status bar's Cancel item while an upload runs (status bar id "status",
 * item id is its label). */
static cui_rect imgm6_status_cancel_rect(yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id(ctx, "status");
    r = cui_get_rect(ctx, cui_make_id(ctx, "Cancel"));
    cui_pop_id(ctx);
    return r;
}

static void imgm6_key(yamd_app *app, yamd_ui *ui, cui_key key) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, 0);
    imgm6_frame(app, ui);
    cui_input_key(ctx, key, false, 0);
    imgm6_frame(app, ui);
}

typedef struct imgm6_clipboard {
    const unsigned char *bytes;
    size_t len;
    const char *name;
    int calls;
} imgm6_clipboard;

static int imgm6_clipboard_get(void *user, unsigned char **data, size_t *len, char *name,
                               size_t name_cap) {
    imgm6_clipboard *c = (imgm6_clipboard *)user;
    unsigned char *copy;
    c->calls++;
    if (!c->bytes || !c->len) return 0;
    copy = (unsigned char *)malloc(c->len);
    if (!copy) return 0;
    memcpy(copy, c->bytes, c->len);
    *data = copy;
    *len = c->len;
    if (name && name_cap) snprintf(name, name_cap, "%s", c->name ? c->name : "");
    return 1;
}

typedef struct imgm6_upload {
    int calls;
    char command[256];
    char path[1024];
    char output[256];
    int fail;
} imgm6_upload;

static int imgm6_upload_run(void *user, const char *command, const char *path, char *out,
                            size_t out_cap, char *err, size_t err_cap) {
    imgm6_upload *u = (imgm6_upload *)user;
    u->calls++;
    do { char *dst_p = u->command; size_t mn = strlen(command ? command : ""); if (mn >= sizeof u->command) mn = sizeof u->command - 1; memcpy(dst_p, command ? command : "", mn); dst_p[mn] = '\0'; } while (0);
    do { char *dst_p = u->path; size_t mn = strlen(path ? path : ""); if (mn >= sizeof u->path) mn = sizeof u->path - 1; memcpy(dst_p, path ? path : "", mn); dst_p[mn] = '\0'; } while (0);
    if (u->fail) {
        if (err && err_cap) snprintf(err, err_cap, "upload stub failed");
        return -1;
    }
    if (out && out_cap) snprintf(out, out_cap, "%s", u->output);
    return 0;
}

typedef struct imgm6_async {
    volatile int started;
    volatile int release;
    volatile int calls;
    char command[256];
    char first_path[1024];
} imgm6_async;

static void imgm6_spin_wait(volatile int *flag) {
    double deadline = yamd_clock_system() + 5.0;
    while (!*flag && yamd_clock_system() < deadline) {
    }
}

/* A blocking upload runner: the first call records the command/path and spins
 * until the test sets release; every call answers an address named after the
 * uploaded file. */
static int imgm6_async_run(void *user, const char *command, const char *path, char *out,
                           size_t out_cap, char *err, size_t err_cap) {
    imgm6_async *a = (imgm6_async *)user;
    const char *p = path ? path : "", *base = p;
    a->calls++;
    if (a->calls == 1) {
        do { char *dst_p = a->command; size_t mn = strlen(command ? command : ""); if (mn >= sizeof a->command) mn = sizeof a->command - 1; memcpy(dst_p, command ? command : "", mn); dst_p[mn] = '\0'; } while (0);
        do { char *dst_p = a->first_path; size_t mn = strlen(path ? path : ""); if (mn >= sizeof a->first_path) mn = sizeof a->first_path - 1; memcpy(dst_p, path ? path : "", mn); dst_p[mn] = '\0'; } while (0);
    }
    a->started = 1;
    while (!a->release) {
    }
    for (; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    if (out && out_cap) snprintf(out, out_cap, "https://cdn.example/%s", base);
    (void)err;
    (void)err_cap;
    return 0;
}

/* TC-IMG-101: inserting a picture (FR-IMG-001/002, loop 11). Pasting image
 * bytes through the clipboard seam copies the file into the configured folder
 * and writes a relative, percent-escaped destination with the ./ prefix;
 * inserting a file with a space in its name escapes the space; a collision gets
 * a free name; KEEP links in place without copying; Ctrl+Shift+I opens the
 * image picker at the document folder; a dropped image file is inserted; the
 * config file carries the new image settings round trip. */
static void case_img_insert(void) {
    /* FR-CLIP-004, FR-FILE-014, FR-IMG-001, FR-IMG-002 */
    char dir[1024], doc_path[1100], cfg[1100], source[1200], folder[1200], target[1300];
    char expected[1300];
    unsigned char *png, *filtered = NULL;
    size_t png_len = 0, got_len = 0;
    unsigned char *got;
    yamd_ui *ui;
    yamd_app app;
    yamd_settings s;
    imgm6_clipboard clip;
    yamd_shell_command cmd;
    static const char kCfg[] =
        "{\n"
        "  \"image_insert_rule\": \"keep\",\n"
        "  \"image_folder\": \"imgfolder\",\n"
        "  \"image_relative_path\": false,\n"
        "  \"image_dot_prefix\": true,\n"
        "  \"image_upload_command\": \"up --x\",\n"
        "  \"image_upload_preset\": \"upic\",\n"
        "  \"image_upload_confirmed\": true\n"
        "}\n";

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    YAMD_CHECK(png != NULL);
    if (!png) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    snprintf(doc_path, sizeof doc_path, "%s/notes.md", dir);
    snprintf(folder, sizeof folder, "%s/pics", dir);

    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(png);
        free(filtered);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    yamd_doc_set_path(&app.doc, doc_path);
    yamd_doc_set_text(&app.doc, "A ", 2);
    app.doc.caret = app.doc.anchor = 2;
    yamd_settings_defaults(&app.settings);
    app.settings.image_insert_rule = YAMD_IMAGE_COPY;
    do { char *dst_p = app.settings.image_folder; size_t mn = strlen(folder); if (mn >= sizeof app.settings.image_folder) mn = sizeof app.settings.image_folder - 1; memcpy(dst_p, folder, mn); dst_p[mn] = '\0'; } while (0);
    app.settings.image_path_relative = 1;
    app.settings.image_path_dot_prefix = 1;
    memset(&clip, 0, sizeof clip);
    clip.bytes = png;
    clip.len = png_len;
    clip.name = "clip.png";
    yamd_app_set_clipboard_image(&app, imgm6_clipboard_get, &clip);

    /* Ctrl+V with a picture on the clipboard copies it and links relatively. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PASTE), 1);
    YAMD_CHECK_INT(clip.calls, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "A ![clip](./pics/clip.png)");
    YAMD_CHECK_INT((int)app.doc.caret, 26);
    snprintf(target, sizeof target, "%s/clip.png", folder);
    YAMD_CHECK(imgm6_file_exists(target));
    got = imgm6_read_file(target, &got_len);
    YAMD_CHECK(got != NULL && got_len == png_len);
    if (got && got_len == png_len) YAMD_CHECK(memcmp(got, png, png_len) == 0);
    free(got);
    /* One undo removes the insertion. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "A ");
    YAMD_CHECK_INT((int)app.doc.caret, 2);

    /* Pasting again when clip.png already exists picks a free sibling name. */
    app.doc.caret = app.doc.anchor = 2;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PASTE), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "A ![clip-1](./pics/clip-1.png)");
    snprintf(target, sizeof target, "%s/clip-1.png", folder);
    YAMD_CHECK(imgm6_file_exists(target));

    /* Inserting a file whose name contains a space copies it and escapes the
     * destination; with the ./ prefix off the relative path has none. */
    snprintf(source, sizeof source, "%s/my pic.png", dir);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));
    yamd_doc_set_text(&app.doc, "", 0);
    app.doc.caret = app.doc.anchor = 0;
    do { char *dst_p = app.settings.image_folder; size_t mn = strlen(folder); if (mn >= sizeof app.settings.image_folder) mn = sizeof app.settings.image_folder - 1; memcpy(dst_p, folder, mn); dst_p[mn] = '\0'; } while (0);
    app.settings.image_insert_rule = YAMD_IMAGE_COPY;
    app.settings.image_path_relative = 1;
    app.settings.image_path_dot_prefix = 0;
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, source), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![my pic](pics/my%20pic.png)");
    snprintf(target, sizeof target, "%s/my pic.png", folder);
    YAMD_CHECK(imgm6_file_exists(target));
    /* The percent-escaped destination resolves back to the copied file. */
    {
        yamd_image_cache *cache = yamd_image_cache_new();
        double iw = 0.0, ih = 0.0;
        YAMD_CHECK(cache != NULL);
        if (cache) {
            yamd_image_cache_set_base_dir(cache, dir);
            YAMD_CHECK_INT(yamd_image_cache_size(cache, "pics/my%20pic.png",
                                                 strlen("pics/my%20pic.png"), &iw, &ih),
                           1);
            YAMD_CHECK_NEAR(iw, 120.0, 0.01);
            YAMD_CHECK_NEAR(ih, 80.0, 0.01);
            yamd_image_cache_free(cache);
        }
    }
    YAMD_CHECK_INT(app.doc.len, strlen("![my pic](pics/my%20pic.png)"));
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");

    /* KEEP links the original in place and does not copy it. */
    snprintf(source, sizeof source, "%s/keep.png", dir);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));
    app.settings.image_insert_rule = YAMD_IMAGE_KEEP;
    app.settings.image_path_relative = 1;
    app.settings.image_path_dot_prefix = 0;
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, source), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![keep](keep.png)");
    snprintf(target, sizeof target, "%s/keep.png", folder);
    YAMD_CHECK_FALSE(imgm6_file_exists(target));
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);

    /* Ctrl+Shift+I returns the Image command; it opens the image picker at
     * the document's folder and Escape closes it without editing. */
    yamd_doc_set_text(&app.doc, "", 0);
    app.doc.caret = app.doc.anchor = 0;
    imgm6_frame_n(&app, ui, 2);
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
#if defined(__APPLE__)
        cui_input_key(ctx, CUI_KEY_I, true, CUI_MOD_PRIMARY | CUI_MOD_CTRL);
        cmd = imgm6_frame(&app, ui);
        cui_input_key(ctx, CUI_KEY_I, false, CUI_MOD_PRIMARY | CUI_MOD_CTRL);
#else
        cui_input_key(ctx, CUI_KEY_I, true, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
        cmd = imgm6_frame(&app, ui);
        cui_input_key(ctx, CUI_KEY_I, false, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
#endif
        cui_input_key(ctx, CUI_KEY_NONE, false, 0);
        YAMD_CHECK_INT(cmd, YAMD_CMD_IMAGE);
        YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
        imgm6_frame_n(&app, ui, 3);
        YAMD_CHECK(app.shell.image_picker_open);
        YAMD_CHECK_STR(app.shell.image_picker_start, dir);
        cui_input_key(ctx, CUI_KEY_ESCAPE, true, 0);
        imgm6_frame(&app, ui);
        cui_input_key(ctx, CUI_KEY_ESCAPE, false, 0);
        imgm6_frame_n(&app, ui, 2);
        YAMD_CHECK_FALSE(app.shell.image_picker_open);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    }

    /* A dropped image file is inserted by the next frame. */
    snprintf(source, sizeof source, "%s/dropped.png", dir);
    {
        char ex[256];
        FILE *f;
        snprintf(ex, sizeof ex, "%.200s/dropped.png", dir);
        f = fopen(ex, "wb");
        YAMD_CHECK(f != NULL);
        if (f) {
            fwrite(png, 1, png_len, f);
            fclose(f);
        }
    }
    app.settings.image_insert_rule = YAMD_IMAGE_COPY;
    app.settings.image_path_relative = 1;
    app.settings.image_path_dot_prefix = 1;
    imgm6_frame_n(&app, ui, 2);
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        const char *paths[1];
        paths[0] = source;
        cui_input_file_drop(ctx, paths, 1, 30.0f, 30.0f);
        imgm6_frame_n(&app, ui, 3);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![dropped](./pics/dropped.png)");
    }
    snprintf(target, sizeof target, "%s/dropped.png", folder);
    YAMD_CHECK(imgm6_file_exists(target));

    /* Settings round trip for the new keys. */
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    YAMD_CHECK(imgm6_write_text(cfg, kCfg));
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.image_insert_rule, YAMD_IMAGE_KEEP);
    snprintf(expected, sizeof expected, "%s/imgfolder", dir);
    YAMD_CHECK_STR(s.image_folder, expected);
    YAMD_CHECK_INT(s.image_path_relative, 0);
    YAMD_CHECK_INT(s.image_path_dot_prefix, 1);
    YAMD_CHECK_STR(s.image_upload_command, "up --x");
    YAMD_CHECK_INT(s.image_upload_preset, YAMD_UPLOAD_PRESET_UPIC);
    YAMD_CHECK_INT(s.image_upload_confirmed, 1);
    snprintf(cfg, sizeof cfg, "%s/out-config.jsonc", dir);
    YAMD_CHECK_INT(yamd_settings_save(&s, cfg), 1);
    memset(&s, 0, sizeof s);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.image_insert_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(s.image_upload_command, "up --x");
    YAMD_CHECK_INT(s.image_upload_preset, YAMD_UPLOAD_PRESET_UPIC);
    YAMD_CHECK_INT(s.image_upload_confirmed, 1);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(png);
    free(filtered);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-102: select a rendered picture and drag a corner (FR-IMG-005, loop 12).
 * A click selects it and shows handles; dragging the bottom-right corner by
 * the same proportion in both directions changes the Markdown image into an
 * <img> tag with the new width and height; dragging an existing <img> changes
 * only its width/height attributes; each resize is one undo step and the
 * layout uses the new box size; a read-only document refuses the drag. */
static void case_img_scale(void) {
    /* FR-IMG-005 */
    char dir[1024], doc_path[1100], image_path[1200];
    unsigned char *png, *filtered = NULL;
    size_t png_len = 0, tag_len;
    yamd_ui *ui;
    yamd_app app;
    double l = 0.0, t = 0.0, w = 0.0, h = 0.0;
    float wx, wy;
    const char *text;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    YAMD_CHECK(png != NULL);
    if (!png) return;
    snprintf(doc_path, sizeof doc_path, "%s/scale.md", dir);
    snprintf(image_path, sizeof image_path, "%s/pic.png", dir);
    YAMD_CHECK(yamd_image_write_file(image_path, png, png_len, NULL, 0));
    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(png);
        free(filtered);
        return;
    }
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    yamd_doc_set_path(&app.doc, doc_path);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "![pic](pic.png)\n", 16));
    app.doc.caret = app.doc.anchor = 0;
    imgm6_frame_n(&app, ui, 4);

    /* The image box is 120 x 80 from the PNG header. */
    YAMD_CHECK_INT(yamd_doc_view_image_rect(&app.shell.view, 0, 15, &l, &t, &w, &h), 1);
    YAMD_CHECK_NEAR(w, 120.0, 0.01);
    YAMD_CHECK_NEAR(h, 80.0, 0.01);

    /* Clicking the middle selects it. */
    wx = app.shell.canvas_x + (float)(l + w * 0.5);
    wy = app.shell.canvas_y + (float)(t + h * 0.5);
    imgm6_click_at(&app, ui, wx, wy);
    YAMD_CHECK_INT(app.shell.image_selected, 1);
    YAMD_CHECK_INT((int)app.shell.image_sel_start, 0);
    YAMD_CHECK_INT((int)app.shell.image_sel_end, 15);

    /* Drag the bottom-right corner: +60 x and +40 y is 1.5x on both axes.
     * The press frame may be at the corner; release commits the new size. */
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        float hx = app.shell.canvas_x + (float)(l + w);
        float hy = app.shell.canvas_y + (float)(t + h);
        cui_input_mouse_move(ctx, hx, hy);
        imgm6_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
        imgm6_frame(&app, ui);
        YAMD_CHECK_INT(app.shell.image_resize_active, 1);
        cui_input_mouse_move(ctx, hx + 60.0f, hy + 40.0f);
        imgm6_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
        imgm6_frame_n(&app, ui, 4);
    }
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "<img src=\"pic.png\" alt=\"pic\" width=\"180\" height=\"120\" />\n");
    text = yamd_doc_text(&app.doc);
    tag_len = strcspn(text, "\n");
    YAMD_CHECK_INT(yamd_doc_view_image_rect(&app.shell.view, 0, tag_len, &l, &t, &w, &h), 1);
    YAMD_CHECK_NEAR(w, 180.0, 0.01);
    YAMD_CHECK_NEAR(h, 120.0, 0.01);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![pic](pic.png)\n");
    imgm6_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_doc_view_image_rect(&app.shell.view, 0, 15, &l, &t, &w, &h), 1);
    YAMD_CHECK_NEAR(w, 120.0, 0.01);
    YAMD_CHECK_NEAR(h, 80.0, 0.01);

    /* An existing <img> tag keeps its src/alt and gets new width/height. */
    YAMD_CHECK(yamd_doc_set_text(
        &app.doc, "<img src=\"pic.png\" alt=\"pic\" width=\"60\" height=\"40\" />\n",
        (size_t)strlen("<img src=\"pic.png\" alt=\"pic\" width=\"60\" height=\"40\" />\n")));
    imgm6_frame_n(&app, ui, 4);
    tag_len = (size_t)strcspn(yamd_doc_text(&app.doc), "\n");
    YAMD_CHECK_INT(yamd_doc_view_image_rect(&app.shell.view, 0, tag_len, &l, &t, &w, &h), 1);
    YAMD_CHECK_NEAR(w, 60.0, 0.01);
    YAMD_CHECK_NEAR(h, 40.0, 0.01);
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        float hx = app.shell.canvas_x + (float)(l + w);
        float hy = app.shell.canvas_y + (float)(t + h);
        cui_input_mouse_move(ctx, hx, hy);
        imgm6_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
        imgm6_frame(&app, ui);
        cui_input_mouse_move(ctx, hx + 30.0f, hy + 20.0f);
        imgm6_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
        imgm6_frame_n(&app, ui, 4);
    }
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "<img src=\"pic.png\" alt=\"pic\" width=\"90\" height=\"60\" />\n");

    /* Read-only refuses the corner drag. */
    YAMD_CHECK(yamd_doc_set_text(
        &app.doc, "<img src=\"pic.png\" alt=\"pic\" width=\"60\" height=\"40\" />\n",
        (size_t)strlen("<img src=\"pic.png\" alt=\"pic\" width=\"60\" height=\"40\" />\n")));
    app.doc.readonly_user = 1;
    imgm6_frame_n(&app, ui, 3);
    tag_len = (size_t)strcspn(yamd_doc_text(&app.doc), "\n");
    YAMD_CHECK_INT(yamd_doc_view_image_rect(&app.shell.view, 0, tag_len, &l, &t, &w, &h), 1);
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        float hx = app.shell.canvas_x + (float)(l + w);
        float hy = app.shell.canvas_y + (float)(t + h);
        cui_input_mouse_move(ctx, hx, hy);
        imgm6_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
        imgm6_frame(&app, ui);
        cui_input_mouse_move(ctx, hx + 30.0f, hy + 20.0f);
        imgm6_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
        imgm6_frame_n(&app, ui, 3);
    }
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "<img src=\"pic.png\" alt=\"pic\" width=\"60\" height=\"40\" />\n");
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(png);
    free(filtered);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-103: renaming an image file rewrites the document's references
 * (FR-IMG-007, loop 13). Relative Markdown destinations, a ./ prefix, and raw
 * <img src> all follow the new name while preserving alt/width/height and the
 * original path style; the edit is one undo step and undoing the file rename
 * restores the old references too. */
static void case_img_rename_refs(void) {
    /* FR-IMG-007 */
    char dir[1024], doc_path[1100], old_path[1200], new_path[1200], out_path[1300];
    unsigned char *png, *filtered = NULL;
    size_t png_len = 0;
    const char *src =
        "![a](assets/pic.png) and ![b](./assets/pic.png)\n\n"
        "<img src=\"assets/pic.png\" alt=\"c\" width=\"12\" height=\"9\" />\n";
    const char *renamed =
        "![a](assets/new.png) and ![b](./assets/new.png)\n\n"
        "<img src=\"assets/new.png\" alt=\"c\" width=\"12\" height=\"9\" />\n";
    yamd_ui *ui;
    yamd_app app;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    YAMD_CHECK(png != NULL);
    if (!png) return;
    snprintf(doc_path, sizeof doc_path, "%s/doc.md", dir);
    snprintf(old_path, sizeof old_path, "%s/assets/pic.png", dir);
    snprintf(new_path, sizeof new_path, "%s/assets/new.png", dir);
    YAMD_CHECK(yamd_image_write_file(old_path, png, png_len, NULL, 0));
    YAMD_CHECK(yamd_image_write_file(doc_path, (const unsigned char *)"x\n", 2, NULL, 0));
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(png);
        free(filtered);
        return;
    }
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    imgm6_frame_n(&app, ui, 2);

    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_RENAME, old_path, "new.png"), 1);
    YAMD_CHECK(imgm6_file_exists(new_path));
    YAMD_CHECK_FALSE(imgm6_file_exists(old_path));
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), renamed);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_app_fs_undo(&app), 1);
    YAMD_CHECK(imgm6_file_exists(old_path));
    YAMD_CHECK_FALSE(imgm6_file_exists(new_path));
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    (void)out_path;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(png);
    free(filtered);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-114: moving an image file to the trash rewrites references in every
 * open document to the new location (FR-IMG-007), preserving relative/./ style
 * and raw <img src>; undoing the trash restores both the file and the
 * references. */
static void case_img_trash_refs(void) {
    /* FR-IMG-007 */
    char dir[1024], doc_path[1100], doc2_path[1100], cfg[1100], image_path[1200];
    char other_path[1200], trashed[1300];
    unsigned char *png, *filtered = NULL;
    size_t png_len = 0;
    const char *src1 =
        "![a](assets/pic.png) and ![b](./assets/pic.png)\n\n"
        "<img src=\"assets/pic.png\" alt=\"c\" width=\"12\" height=\"9\" />\n\n"
        "![z](assets/other.png)\n";
    const char *want1 =
        "![a](trash/pic.png) and ![b](./trash/pic.png)\n\n"
        "<img src=\"trash/pic.png\" alt=\"c\" width=\"12\" height=\"9\" />\n\n"
        "![z](assets/other.png)\n";
    const char *src2 = "![d](assets/pic.png) ![z2](assets/other.png)\n";
    const char *want2 = "![d](trash/pic.png) ![z2](assets/other.png)\n";
    yamd_ui *ui;
    yamd_app app;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    YAMD_CHECK(png != NULL);
    if (!png) return;
    snprintf(doc_path, sizeof doc_path, "%s/doc.md", dir);
    snprintf(doc2_path, sizeof doc2_path, "%s/doc2.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(image_path, sizeof image_path, "%s/assets/pic.png", dir);
    snprintf(other_path, sizeof other_path, "%s/assets/other.png", dir);
    snprintf(trashed, sizeof trashed, "%s/trash/pic.png", dir);
    YAMD_CHECK(yamd_image_write_file(image_path, png, png_len, NULL, 0));
    YAMD_CHECK(yamd_image_write_file(other_path, png, png_len, NULL, 0));
    YAMD_CHECK(imgm6_write_text(doc_path, "x\n"));
    YAMD_CHECK(imgm6_write_text(doc2_path, src2));
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(png);
        free(filtered);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src1, strlen(src1)));
    YAMD_CHECK_INT(yamd_app_open(&app, doc2_path), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src2, strlen(src2)));
    imgm6_frame_n(&app, ui, 2);

    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_TRASH, image_path, NULL), 1);
    YAMD_CHECK_STR(app.message, "Moved to Trash");
    YAMD_CHECK_FALSE(imgm6_file_exists(image_path));
    YAMD_CHECK(imgm6_file_exists(trashed));
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), want2);
    YAMD_CHECK_STR(yamd_doc_text(&app.tabs[0].doc), want1);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src2);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, want2, strlen(want2)));

    YAMD_CHECK_INT(yamd_app_fs_undo(&app), 1);
    YAMD_CHECK(imgm6_file_exists(image_path));
    YAMD_CHECK_FALSE(imgm6_file_exists(trashed));
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src2);
    YAMD_CHECK_STR(yamd_doc_text(&app.tabs[0].doc), src1);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(png);
    free(filtered);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-104: the upload command (FR-IMG-008, loop 14). Uploading all local
 * images runs the configured command on the background worker with each
 * unique image path and replaces the Markdown and <img> destinations with the
 * returned address (trimmed). The first run shows the complete command line
 * for confirmation and persists the choice; Cancel runs nothing; a failing
 * command leaves the source unchanged; a configured command runs without a
 * second prompt once confirmed. */
static void case_img_upload(void) {
    /* FR-IMG-008 */
    char dir[1024], doc_path[1100], image_path[1200], cfg[1100], cfg_text[2048];
    unsigned char *png, *filtered = NULL;
    size_t png_len = 0;
    const char *src =
        "![a](assets/pic.png)\n\n"
        "<img src=\"assets/pic.png\" alt=\"h\" width=\"20\" height=\"10\" />\n";
    const char *uploaded =
        "![a](https://cdn.example/u.png)\n\n"
        "<img src=\"https://cdn.example/u.png\" alt=\"h\" width=\"20\" height=\"10\" />\n";
    yamd_ui *ui;
    yamd_app app;
    imgm6_upload probe;
    cui_rect r;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    YAMD_CHECK(png != NULL);
    if (!png) return;
    snprintf(doc_path, sizeof doc_path, "%s/up.md", dir);
    snprintf(image_path, sizeof image_path, "%s/assets/pic.png", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    YAMD_CHECK(yamd_image_write_file(image_path, png, png_len, NULL, 0));
    YAMD_CHECK(imgm6_write_text(doc_path, "x\n"));
    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(png);
        free(filtered);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    app.settings.image_upload_command[0] = '\0';
    snprintf(app.settings.image_upload_command, sizeof app.settings.image_upload_command,
             "yt-upload --flag");
    app.settings.image_upload_confirmed = 0;
    memset(&probe, 0, sizeof probe);
    snprintf(probe.output, sizeof probe.output, "  https://cdn.example/u.png \r\n");
    app.upload_run = NULL;
    yamd_app_set_upload_runner(&app, imgm6_upload_run, &probe);

    /* First run: the modal shows the complete command line, nothing runs. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UPLOAD_IMAGES), 1);
    YAMD_CHECK(app.shell.upload_confirm_open);
    YAMD_CHECK_INT(probe.calls, 0);
    YAMD_CHECK(strstr(app.shell.upload_confirm_text, "yt-upload --flag") != NULL);
    YAMD_CHECK(strstr(app.shell.upload_confirm_text, "pic.png") != NULL);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.upload_confirm_open);
    r = imgm6_dialog_rect(ui, "Run Upload Command", "Upload");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    /* The command runs on the worker thread; the frame poll applies it. */
    yamd_app_flush_upload(&app);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(probe.calls, 1); /* both references resolve to one file */
    YAMD_CHECK_STR(probe.command, "yt-upload --flag");
    YAMD_CHECK(strstr(probe.path, "pic.png") != NULL);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), uploaded);
    YAMD_CHECK_INT(app.settings.image_upload_confirmed, 1);
    YAMD_CHECK(imgm6_file_exists(cfg));
    cfg_text[0] = '\0';
    {
        FILE *f = fopen(cfg, "rb");
        if (f) {
            size_t n = fread(cfg_text, 1, sizeof cfg_text - 1, f);
            cfg_text[n] = '\0';
            fclose(f);
        }
    }
    YAMD_CHECK(strstr(cfg_text, "\"image_upload_confirmed\": true") != NULL);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* Now confirmed: the command starts in the background directly without
     * the modal. */
    probe.calls = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UPLOAD_IMAGES), 1);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    yamd_app_flush_upload(&app);
    YAMD_CHECK_INT(probe.calls, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), uploaded);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* Cancel at the confirmation: nothing runs and the source stays. */
    app.settings.image_upload_confirmed = 0;
    probe.calls = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UPLOAD_IMAGES), 1);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.upload_confirm_open);
    r = imgm6_dialog_rect(ui, "Run Upload Command", "Cancel");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    YAMD_CHECK_INT(probe.calls, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* A failing background command leaves the document unchanged and reports
     * the failure once its result is polled. */
    app.settings.image_upload_confirmed = 1;
    probe.fail = 1;
    probe.calls = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UPLOAD_IMAGES), 1);
    yamd_app_flush_upload(&app);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(probe.calls, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK(strstr(app.message, "failed") != NULL);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(png);
    free(filtered);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-105: a damaged picture (loop 15). A file that exists but is not a
 * decodable image shows a placeholder box carrying the destination path (with
 * an empty alt) or the alt text, for both Markdown images and raw <img> tags,
 * and painting the document never crashes; the cache records the failure. */
static void case_img_broken(void) {
    char dir[1024], doc_path[1100], broken[1200];
    const yamd_box *block, *pic;
    yamd_ui *ui;
    yamd_app app;
    yamd_image_cache *cache;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(doc_path, sizeof doc_path, "%s/broken.md", dir);
    snprintf(broken, sizeof broken, "%s/broken.png", dir);
    YAMD_CHECK(yamd_image_write_file(broken, (const unsigned char *)"this is not an image",
                                     20, NULL, 0));
    YAMD_CHECK(imgm6_write_text(doc_path, "x\n"));
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);

    YAMD_CHECK(yamd_doc_set_text(&app.doc, "![](broken.png)\n", 16));
    imgm6_frame_n(&app, ui, 4);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    YAMD_CHECK(block != NULL);
    pic = imgm6_find_image(block);
    YAMD_CHECK(pic != NULL);
    if (pic) {
        YAMD_CHECK(pic->w > 0.0 && pic->h > 0.0);
        YAMD_CHECK(pic->alt != NULL && strcmp(pic->alt, "broken.png") == 0);
    }
    cache = yamd_doc_view_image_cache(&app.shell.view);
    YAMD_CHECK(cache != NULL);
    if (cache) YAMD_CHECK(yamd_image_cache_failures(cache) > 0);
    YAMD_CHECK(yamd_doc_view_canvas(&app.shell.view) != NULL);

    /* A raw <img> with an empty alt shows the path too; with an alt it shows
     * the alt. Neither crashes the paint. */
    YAMD_CHECK(yamd_doc_set_text(
        &app.doc, "<img src=\"broken.png\" alt=\"\" width=\"40\" height=\"20\" />\n",
        strlen("<img src=\"broken.png\" alt=\"\" width=\"40\" height=\"20\" />\n")));
    imgm6_frame_n(&app, ui, 4);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    pic = imgm6_find_image(block);
    YAMD_CHECK(pic != NULL);
    if (pic) {
        YAMD_CHECK(pic->w > 0.0 && pic->h > 0.0);
        YAMD_CHECK(pic->alt != NULL && strcmp(pic->alt, "broken.png") == 0);
    }
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "![missing](broken.png)\n",
                                   strlen("![missing](broken.png)\n")));
    imgm6_frame_n(&app, ui, 4);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    pic = imgm6_find_image(block);
    YAMD_CHECK(pic != NULL);
    if (pic) YAMD_CHECK(pic->alt != NULL && strcmp(pic->alt, "missing") == 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}


/* TC-IMG-106: typora-root-url (FR-IMG-006). Front matter `typora-root-url`
 * becomes the base directory for relative image destinations: parsing trims
 * spaces and quotes, base computation joins a relative (or leading `/`) root
 * to the document folder, setting/updating/clearing the key edits the front
 * matter in one undo step, the rendered view resolves pictures through the
 * root and re-resolves when the key is edited, and inserting a picture writes
 * its destination relative to the root. */
static void case_img_root_url(void) {
    /* FR-IMG-006, FR-MD-014 */
    char dir[1024], doc_path[1100], pic_path[1200], alt_path[1200], source[1200], expected[1200];
    char buf[1024];
    unsigned char *png;
    unsigned char *filtered = NULL;
    size_t png_len = 0, pos;
    const yamd_box *pic;
    yamd_ui *ui;
    yamd_app app;
    yamd_doc tdoc;
    const char *src_render =
        "---\n"
        "typora-root-url: ./assets\n"
        "---\n"
        "\n"
        "![](pic.png)\n";
    const char *src_alt = "---\ntypora-root-url: ./assets\n---\n\n![](alt.png)\n";
    const char *src_insert = "---\ntypora-root-url: ./assets\n---\n\n";
    static const char *const k_fm_title = "---\ntitle: demo\ntypora-root-url: ./assets\n---\n\nbody\n";

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    YAMD_CHECK(png != NULL);
    if (!png) return;

    /* Direct root parsing. */
    YAMD_CHECK_INT(yamd_image_root_url(
                       "---\ntitle: x\ntypora-root-url: ./assets\n---\nbody\n",
                       strlen("---\ntitle: x\ntypora-root-url: ./assets\n---\nbody\n"), buf,
                       sizeof buf),
                   1);
    YAMD_CHECK_STR(buf, "./assets");
    YAMD_CHECK_INT(yamd_image_root_url("---\ntypora-root-url: \"./pics\"\n---\n",
                                       strlen("---\ntypora-root-url: \"./pics\"\n---\n"), buf,
                                       sizeof buf),
                   1);
    YAMD_CHECK_STR(buf, "./pics");
    YAMD_CHECK_INT(yamd_image_root_url("---\ntitle: x\n---\n", 20, buf, sizeof buf), 0);
    YAMD_CHECK_STR(buf, "");
    YAMD_CHECK_INT(yamd_image_root_url("---\r\ntypora-root-url:   assets  \r\n---\r\n",
                                       strlen("---\r\ntypora-root-url:   assets  \r\n---\r\n"),
                                       buf, sizeof buf),
                   1);
    YAMD_CHECK_STR(buf, "assets");
    YAMD_CHECK_INT(yamd_image_root_url("typora-root-url: x\n",
                                       strlen("typora-root-url: x\n"), buf, sizeof buf),
                   0);
    YAMD_CHECK_INT(yamd_image_root_url("---\ntypora-root-url: x\n",
                                       strlen("---\ntypora-root-url: x\n"), buf, sizeof buf),
                   0);
    YAMD_CHECK_INT(yamd_image_root_url("---\ntypora-root-url:/n---/n",
                                       strlen("---\ntypora-root-url:/n---/n"), buf, sizeof buf),
                   0);

    /* Base directory joins the document folder and a relative or leading `/`
     * root; no path and no root yields NULL (working directory). */
    snprintf(doc_path, sizeof doc_path, "%s/notes.md", dir);
    snprintf(expected, sizeof expected, "%s/assets", dir);
    YAMD_CHECK_INT(yamd_image_base_dir(doc_path, "./assets", buf, sizeof buf), 1);
    YAMD_CHECK(yamd_image_path_equal(buf, expected));
    YAMD_CHECK_INT(yamd_image_base_dir(doc_path, "/assets", buf, sizeof buf), 1);
    YAMD_CHECK(yamd_image_path_equal(buf, expected));
    YAMD_CHECK_INT(yamd_image_base_dir(doc_path, "./", buf, sizeof buf), 1);
    YAMD_CHECK(yamd_image_path_equal(buf, dir));
    YAMD_CHECK_INT(yamd_image_base_dir(NULL, NULL, buf, sizeof buf), 0);

    /* Setting, updating and clearing typora-root-url in front matter. */
    yamd_doc_init(&tdoc);
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, "./assets"), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "---\ntypora-root-url: ./assets\n---\n");
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, "./assets"), 0);
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, "./img"), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "---\ntypora-root-url: ./img\n---\n");
    YAMD_CHECK_INT(yamd_doc_undo(&tdoc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "---\ntypora-root-url: ./assets\n---\n");
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, ""), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "");
    YAMD_CHECK_INT(yamd_doc_set_text(&tdoc, "hello\n", 6), 1);
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, "./assets"), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "---\ntypora-root-url: ./assets\n---\n\nhello\n");
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, ""), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "hello\n");
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, ""), 0);

    /* Existing front matter keeps its other keys; clearing the key keeps the
     * block; clearing a block whose only key it was removes the block. */
    YAMD_CHECK_INT(yamd_doc_set_text(&tdoc, k_fm_title, strlen(k_fm_title)), 1);
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, "./img"), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "---\ntitle: demo\ntypora-root-url: ./img\n---\n\nbody\n");
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, ""), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "---\ntitle: demo\n---\n\nbody\n");
    YAMD_CHECK_INT(yamd_doc_set_text(&tdoc, "---\ntitle: demo\n---\nbody\n",
                                     strlen("---\ntitle: demo\n---\nbody\n")),
                   1);
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, "./pics"), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "---\ntitle: demo\ntypora-root-url: ./pics\n---\nbody\n");
    YAMD_CHECK_INT(yamd_doc_set_text(&tdoc, "---\ntypora-root-url: ./x\n---\n\nbody\n",
                                     strlen("---\ntypora-root-url: ./x\n---\n\nbody\n")),
                   1);
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, ""), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc), "body\n");
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, "./bad\nvalue"), 0);

    /* CRLF documents keep CRLF in the inserted front matter. */
    YAMD_CHECK_INT(yamd_doc_set_text(&tdoc, "---\r\ntitle: x\r\n---\r\n",
                                     strlen("---\r\ntitle: x\r\n---\r\n")),
                   1);
    tdoc.eol = YAMD_EOL_CRLF;
    YAMD_CHECK_INT(yamd_image_set_root_url(&tdoc, "./a"), 1);
    YAMD_CHECK_STR(yamd_doc_text(&tdoc),
                   "---\r\ntitle: x\r\ntypora-root-url: ./a\r\n---\r\n");
    tdoc.eol = YAMD_EOL_LF;
    yamd_doc_free(&tdoc);

    /* Rendering resolves relative destinations from the root. */
    snprintf(pic_path, sizeof pic_path, "%s/assets/pic.png", dir);
    snprintf(alt_path, sizeof alt_path, "%s/other/alt.png", dir);
    YAMD_CHECK(yamd_image_write_file(pic_path, png, png_len, NULL, 0));
    YAMD_CHECK(yamd_image_write_file(alt_path, png, png_len, NULL, 0));
    snprintf(doc_path, sizeof doc_path, "%s/root.md", dir);
    YAMD_CHECK(imgm6_write_text(doc_path, src_render));
    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(png);
        free(filtered);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    imgm6_frame_n(&app, ui, 4);
    pic = imgm6_view_any_image(&app.shell.view);
    YAMD_CHECK(pic != NULL);
    if (pic) {
        YAMD_CHECK_NEAR(pic->w, 120.0, 0.01);
        YAMD_CHECK_NEAR(pic->h, 80.0, 0.01);
        YAMD_CHECK(pic->alt == NULL);
    }

    /* Editing only the root key re-resolves the same relative reference. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src_alt, strlen(src_alt)));
    imgm6_frame_n(&app, ui, 4);
    pic = imgm6_view_any_image(&app.shell.view);
    YAMD_CHECK(pic != NULL);
    if (pic) YAMD_CHECK(pic->alt != NULL && strcmp(pic->alt, "alt.png") == 0);
    pos = (size_t)(strstr(src_alt, "./assets") - src_alt);
    YAMD_CHECK_INT(yamd_doc_replace(&app.doc, pos, pos + 8, "./other", 7), 1);
    imgm6_frame_n(&app, ui, 4);
    pic = imgm6_view_any_image(&app.shell.view);
    YAMD_CHECK(pic != NULL);
    if (pic) {
        YAMD_CHECK_NEAR(pic->w, 120.0, 0.01);
        YAMD_CHECK_NEAR(pic->h, 80.0, 0.01);
        YAMD_CHECK(pic->alt == NULL);
    }

    /* Inserting with the root set copies into <doc>/assets but writes the
     * destination relative to the root: just the file name. */
    snprintf(source, sizeof source, "%s/inbox/newpic.png", dir);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src_insert, strlen(src_insert)));
    app.doc.caret = app.doc.anchor = app.doc.len;
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, source), 1);
    {
        char want[512];
        snprintf(want, sizeof want, "%s![newpic](newpic.png)", src_insert);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);
    }
    snprintf(pic_path, sizeof pic_path, "%s/assets/newpic.png", dir);
    YAMD_CHECK(imgm6_file_exists(pic_path));
    imgm6_frame_n(&app, ui, 4);
    pic = imgm6_view_any_image(&app.shell.view);
    YAMD_CHECK(pic != NULL);
    if (pic) YAMD_CHECK_NEAR(pic->w, 120.0, 0.01);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src_insert);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(png);
    free(filtered);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-107: the Image Operations panel (FR-IMG-001/002/006/007/008, docs/03
 * §3.7). The real modal opens with the current save rule, root path and
 * default target folder, shows every control; "Insert local image..." closes
 * it and opens the image picker; the rule select saves the choice and keeps
 * the panel; typing a root path and pressing "Set root path" writes front
 * matter in one undo step; "Copy all images" moves referenced pictures to the
 * target folder and rewrites the document; "Browse..." opens the folder picker
 * (Esc closes it); "Close" closes the panel; read-only disables the editing
 * buttons. */
static void case_img_ops_panel(void) {
    /* FR-IMG-001 */
    char dir[1024], doc_path[1100], folder[1200], target[1200], cfg[1100];
    unsigned char *png, *png2, *filtered = NULL, *filtered2 = NULL;
    size_t png_len = 0, png2_len = 0;
    const char *src =
        "---\n"
        "title: demo\n"
        "---\n"
        "\n"
        "![one](pics/one.png)\n"
        "\n"
        "![two](pics/two.png)\n";
    const char *inserted =
        "---\n"
        "title: demo\n"
        "typora-root-url: ./pics\n"
        "---\n"
        "\n"
        "![one](pics/one.png)\n"
        "\n"
        "![two](pics/two.png)\n";
    const char *copied =
        "---\n"
        "title: demo\n"
        "---\n"
        "\n"
        "![one](assets/one.png)\n"
        "\n"
        "![two](assets/two.png)\n";
    yamd_settings saved;
    yamd_ui *ui;
    yamd_app app;
    cui_rect r;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    png2 = imgm6_png_dim(40, 30, &filtered2, &png2_len);
    YAMD_CHECK(png != NULL && png2 != NULL);
    if (!png || !png2) {
        free(png);
        free(png2);
        free(filtered);
        free(filtered2);
        yamd_test_temp_cleanup(dir);
        return;
    }
    snprintf(doc_path, sizeof doc_path, "%s/notes.md", dir);
    snprintf(folder, sizeof folder, "%s/pics", dir);
    snprintf(target, sizeof target, "%s/pics/one.png", dir);
    YAMD_CHECK(yamd_image_write_file(target, png, png_len, NULL, 0));
    snprintf(target, sizeof target, "%s/pics/two.png", dir);
    YAMD_CHECK(yamd_image_write_file(target, png2, png2_len, NULL, 0));
    YAMD_CHECK(imgm6_write_text(doc_path, src));
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    ui = yamd_ui_create(1100, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(png);
        free(png2);
        free(filtered);
        free(filtered2);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    imgm6_frame_n(&app, ui, 3);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    YAMD_CHECK(app.shell.image_ops_open);
    YAMD_CHECK_INT(app.shell.image_ops_rule, YAMD_IMAGE_COPY);
    YAMD_CHECK_STR(app.shell.image_ops_root, "");
    snprintf(folder, sizeof folder, "%s/assets", dir);
    YAMD_CHECK(yamd_image_path_equal(app.shell.image_ops_folder, folder));
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(imgm6_panel_rect(ui, "Insert local image...").w > 0.0f);
    YAMD_CHECK(imgm6_panel_rect(ui, "rule").w > 0.0f);
    YAMD_CHECK(imgm6_panel_rect(ui, "root").w > 0.0f);
    YAMD_CHECK(imgm6_panel_rect(ui, "Set root path").w > 0.0f);
    YAMD_CHECK(imgm6_panel_rect(ui, "folder").w > 0.0f);
    YAMD_CHECK(imgm6_panel_rect(ui, "Browse...").w > 0.0f);
    YAMD_CHECK(imgm6_panel_rect(ui, "Upload all images").w > 0.0f);
    YAMD_CHECK(imgm6_panel_rect(ui, "Copy all images").w > 0.0f);
    YAMD_CHECK(imgm6_panel_rect(ui, "Move all images").w > 0.0f);
    YAMD_CHECK(imgm6_panel_rect(ui, "Close").w > 0.0f);

    /* Insert local image: the panel closes and the image picker opens at the
     * document folder; Escape closes the picker without editing. */
    imgm6_panel_click(&app, ui, "Insert local image...");
    YAMD_CHECK_FALSE(app.shell.image_ops_open);
    YAMD_CHECK(app.shell.image_picker_open);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    imgm6_key(&app, ui, CUI_KEY_ESCAPE);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.image_picker_open);

    /* The save rule select changes image_insert_rule, persists config.jsonc
     * and leaves the panel open. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    r = imgm6_panel_rect(ui, "rule");
    imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_key(&app, ui, CUI_KEY_UP);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.settings.image_insert_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_INT(app.shell.image_ops_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK(app.shell.image_ops_open);
    YAMD_CHECK_INT(yamd_settings_load(&saved, cfg), 1);
    YAMD_CHECK_INT(saved.image_insert_rule, YAMD_IMAGE_KEEP);

    /* Typing the root path and pressing Set root path writes front matter. */
    r = imgm6_panel_rect(ui, "root");
    imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_frame_n(&app, ui, 2);
    cui_input_text(yamd_ui_ctx(ui), "./pics");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.image_ops_root, "./pics");
    imgm6_panel_click(&app, ui, "Set root path");
    YAMD_CHECK_FALSE(app.shell.image_ops_open);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), inserted);
    YAMD_CHECK(strstr(app.message, "root path set") != NULL);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* Copy all images through the panel: destination folder is the prefilled
     * default, one undo step restores the document and originals stay. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Copy all images");
    YAMD_CHECK_FALSE(app.shell.image_ops_open);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), copied);
    snprintf(target, sizeof target, "%s/assets/one.png", dir);
    YAMD_CHECK(imgm6_file_exists(target));
    snprintf(target, sizeof target, "%s/assets/two.png", dir);
    YAMD_CHECK(imgm6_file_exists(target));
    snprintf(target, sizeof target, "%s/pics/one.png", dir);
    YAMD_CHECK(imgm6_file_exists(target));
    YAMD_CHECK(strstr(app.message, "Copied 2 images") != NULL);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* Browse opens the folder picker; Escape closes it, Close shuts the panel. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Browse...");
    YAMD_CHECK(app.shell.image_ops_folder_picker_open);
    imgm6_key(&app, ui, CUI_KEY_ESCAPE);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.image_ops_folder_picker_open);
    if (app.shell.image_ops_open) {
        imgm6_panel_click(&app, ui, "Close");
        YAMD_CHECK_FALSE(app.shell.image_ops_open);
    }

    /* Read-only: editing buttons are disabled and do nothing; Close works. */
    app.doc.readonly_user = 1;
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    r = imgm6_panel_rect(ui, "Insert local image...");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK(app.shell.image_ops_open);
    YAMD_CHECK_FALSE(app.shell.image_picker_open);
    YAMD_CHECK_INT(app.shell.image_op_pending, 0);
    app.doc.readonly_user = 0;
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Close");
    YAMD_CHECK_FALSE(app.shell.image_ops_open);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(png);
    free(png2);
    free(filtered);
    free(filtered2);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-108: move or copy all images (FR-IMG-007). Duplicate references to
 * one file upload/relocate the file once; collisions pick a free name; missing
 * files and remote destinations stay untouched; markdown destinations and
 * <img src> are rewritten in one undo step; spaces stay percent-escaped; a
 * relative path root makes destinations relative to the root; an image already
 * in the target folder is left alone. */
static void case_img_relocate_all(void) {
    /* FR-IMG-007 */
    char dir[1024], doc_path[1100], pics[1100], target[1100], source[1200], dest[1300];
    char base[1200], root[1024], expected[1200];
    unsigned char *png, *png2, *filtered = NULL, *filtered2 = NULL, *got = NULL;
    size_t png_len = 0, png2_len = 0, got_len = 0;
    yamd_doc doc;
    yamd_settings settings;
    yamd_image_reloc_report rep;
    char err[256];
    const char *src_copy =
        "![a](pics/one.png)\n"
        "![a2](./pics/one.png)\n"
        "![s](pics/my%20pic.png)\n"
        "<img src=\"pics/two.png\" alt=\"t\" width=\"30\" height=\"20\" />\n"
        "![r](https://example.com/x.png)\n"
        "![m](pics/missing.png)\n";
    const char *want_copy =
        "![a](copied/one.png)\n"
        "![a2](copied/one.png)\n"
        "![s](copied/my%20pic.png)\n"
        "<img src=\"copied/two-1.png\" alt=\"t\" width=\"30\" height=\"20\" />\n"
        "![r](https://example.com/x.png)\n"
        "![m](pics/missing.png)\n";
    const char *want_move =
        "![a](moved/one.png)\n"
        "![a2](moved/one.png)\n"
        "![s](moved/my%20pic.png)\n"
        "<img src=\"moved/two.png\" alt=\"t\" width=\"30\" height=\"20\" />\n"
        "![r](https://example.com/x.png)\n"
        "![m](pics/missing.png)\n";
    const char *src_root = "---\ntypora-root-url: ./pics\n---\n\n![x](one.png)\n";
    const char *src_dot = "![x](pics/one.png)\n";
    const char *src_same = "![i](inplace/pic.png)\n";

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    png2 = imgm6_png_dim(40, 30, &filtered2, &png2_len);
    YAMD_CHECK(png != NULL && png2 != NULL);
    if (!png || !png2) {
        free(png);
        free(png2);
        free(filtered);
        free(filtered2);
        yamd_test_temp_cleanup(dir);
        return;
    }
    snprintf(doc_path, sizeof doc_path, "%s/doc.md", dir);
    snprintf(pics, sizeof pics, "%s/pics", dir);
    snprintf(source, sizeof source, "%s/one.png", pics);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));
    snprintf(source, sizeof source, "%s/two.png", pics);
    YAMD_CHECK(yamd_image_write_file(source, png2, png2_len, NULL, 0));
    snprintf(source, sizeof source, "%s/my pic.png", pics);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));

    yamd_settings_defaults(&settings);
    settings.image_path_relative = 1;
    settings.image_path_dot_prefix = 0;
    settings.remote_images = 0; /* this case covers local files; remote download is TC-IMG-113 */
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_path(&doc, doc_path));
    YAMD_CHECK(yamd_doc_set_text(&doc, src_copy, strlen(src_copy)));

    /* A different file already named two.png in the target folder forces a
     * free sibling name. */
    snprintf(target, sizeof target, "%s/copied", dir);
    snprintf(dest, sizeof dest, "%s/two.png", target);
    YAMD_CHECK(yamd_image_write_file(dest, (const unsigned char *)"keep", 4, NULL, 0));
    memset(&rep, 0, sizeof rep);
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_image_relocate_all(&doc, doc_path, dir, target, 0, &settings, &rep, err,
                                           sizeof err),
                   1);
    YAMD_CHECK_INT(rep.copied, 3);
    YAMD_CHECK_INT(rep.moved, 0);
    YAMD_CHECK_INT(rep.skipped, 1);
    YAMD_CHECK_INT(rep.rewritten, 4);
    YAMD_CHECK_STR(yamd_doc_text(&doc), want_copy);
    snprintf(dest, sizeof dest, "%s/one.png", target);
    YAMD_CHECK(imgm6_file_exists(dest));
    snprintf(dest, sizeof dest, "%s/my pic.png", target);
    YAMD_CHECK(imgm6_file_exists(dest));
    snprintf(dest, sizeof dest, "%s/two-1.png", target);
    YAMD_CHECK(imgm6_file_exists(dest));
    got = imgm6_read_file(dest, &got_len);
    YAMD_CHECK(got != NULL && got_len == png2_len);
    if (got && got_len == png2_len) YAMD_CHECK(memcmp(got, png2, png2_len) == 0);
    free(got);
    got = NULL;
    snprintf(dest, sizeof dest, "%s/two.png", target);
    got = imgm6_read_file(dest, &got_len);
    YAMD_CHECK(got != NULL && got_len == 4 && memcmp(got, "keep", 4) == 0);
    free(got);
    got = NULL;
    /* Originals remain for copy; one undo restores the whole document. */
    snprintf(source, sizeof source, "%s/one.png", pics);
    YAMD_CHECK(imgm6_file_exists(source));
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), src_copy);

    /* Move: copies into the target and removes the originals; missing and
     * remote references stay untouched. */
    snprintf(target, sizeof target, "%s/moved", dir);
    memset(&rep, 0, sizeof rep);
    YAMD_CHECK_INT(yamd_image_relocate_all(&doc, doc_path, dir, target, 1, &settings, &rep, err,
                                           sizeof err),
                   1);
    YAMD_CHECK_INT(rep.copied, 0);
    YAMD_CHECK_INT(rep.moved, 3);
    YAMD_CHECK_INT(rep.skipped, 1);
    YAMD_CHECK_INT(rep.rewritten, 4);
    YAMD_CHECK_STR(yamd_doc_text(&doc), want_move);
    snprintf(source, sizeof source, "%s/one.png", pics);
    YAMD_CHECK_FALSE(imgm6_file_exists(source));
    snprintf(source, sizeof source, "%s/two.png", pics);
    YAMD_CHECK_FALSE(imgm6_file_exists(source));
    snprintf(source, sizeof source, "%s/my pic.png", pics);
    YAMD_CHECK_FALSE(imgm6_file_exists(source));
    snprintf(dest, sizeof dest, "%s/one.png", target);
    YAMD_CHECK(imgm6_file_exists(dest));
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), src_copy);

    /* Root-relative copy: the picture resolves from ./pics and the rewritten
     * destination is relative to that root. */
    snprintf(source, sizeof source, "%s/one.png", pics);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));
    YAMD_CHECK(yamd_doc_set_text(&doc, src_root, strlen(src_root)));
    root[0] = '\0';
    YAMD_CHECK_INT(yamd_image_root_url(src_root, strlen(src_root), root, sizeof root), 1);
    YAMD_CHECK_STR(root, "./pics");
    YAMD_CHECK_INT(yamd_image_base_dir(doc_path, root, base, sizeof base), 1);
    snprintf(target, sizeof target, "%s/relocated", dir);
    memset(&rep, 0, sizeof rep);
    YAMD_CHECK_INT(yamd_image_relocate_all(&doc, doc_path, base, target, 0, &settings, &rep, err,
                                           sizeof err),
                   1);
    YAMD_CHECK_STR(yamd_doc_text(&doc),
                   "---\ntypora-root-url: ./pics\n---\n\n![x](../relocated/one.png)\n");
    YAMD_CHECK_INT(rep.copied, 1);
    YAMD_CHECK_INT(rep.rewritten, 1);
    snprintf(dest, sizeof dest, "%s/one.png", target);
    YAMD_CHECK(imgm6_file_exists(dest));

    /* The ./ prefix setting applies to rewritten relative destinations. */
    snprintf(source, sizeof source, "%s/one.png", pics);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));
    YAMD_CHECK(yamd_doc_set_text(&doc, src_dot, strlen(src_dot)));
    settings.image_path_dot_prefix = 1;
    snprintf(target, sizeof target, "%s/dotted", dir);
    memset(&rep, 0, sizeof rep);
    YAMD_CHECK_INT(yamd_image_relocate_all(&doc, doc_path, dir, target, 0, &settings, &rep, err,
                                           sizeof err),
                   1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "![x](./dotted/one.png)\n");
    settings.image_path_dot_prefix = 0;

    /* A picture already in the target folder is left where it is. */
    snprintf(target, sizeof target, "%s/inplace", dir);
    snprintf(source, sizeof source, "%s/pic.png", target);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));
    YAMD_CHECK(yamd_doc_set_text(&doc, src_same, strlen(src_same)));
    memset(&rep, 0, sizeof rep);
    YAMD_CHECK_INT(yamd_image_relocate_all(&doc, doc_path, dir, target, 1, &settings, &rep, err,
                                           sizeof err),
                   1);
    YAMD_CHECK_INT(rep.copied, 0);
    YAMD_CHECK_INT(rep.moved, 0);
    YAMD_CHECK_INT(rep.rewritten, 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), src_same);
    YAMD_CHECK(imgm6_file_exists(source));
    (void)expected;

    yamd_doc_free(&doc);
    free(png);
    free(png2);
    free(filtered);
    free(filtered2);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-109: background upload progress and cancellation (FR-008, docs/03
 * §3.9.13). The command runs on the worker while the UI keeps painting: the
 * status bar shows "Uploading done/total" with a Cancel item while the document
 * still holds local paths; once the worker finishes the frame poll replaces
 * both destinations; clicking the status bar's Cancel discards the result and
 * leaves the document alone; the upload insert rule writes the local path
 * first and replaces it when the background command answers; the first-run
 * confirmation still guards an upload-rule insert. */
static void case_img_upload_background(void) {
    /* FR-CLIP-004, FR-IMG-008 */
    char dir[1024], doc_path[1100], img_a[1200], img_b[1200], source[1200], cfg[1100];
    unsigned char *png, *png2, *filtered = NULL, *filtered2 = NULL;
    size_t png_len = 0, png2_len = 0;
    const char *src = "![a](assets/a.png)\n\n![b](assets/b.png)\n";
    const char *uploaded =
        "![a](https://cdn.example/a.png)\n\n![b](https://cdn.example/b.png)\n";
    yamd_ui *ui;
    yamd_app app;
    imgm6_async probe;
    cui_rect r;
    int done = 0, total = 0;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    png2 = imgm6_png_dim(40, 30, &filtered2, &png2_len);
    YAMD_CHECK(png != NULL && png2 != NULL);
    if (!png || !png2) {
        free(png);
        free(png2);
        free(filtered);
        free(filtered2);
        yamd_test_temp_cleanup(dir);
        return;
    }
    snprintf(img_a, sizeof img_a, "%s/assets/a.png", dir);
    snprintf(img_b, sizeof img_b, "%s/assets/b.png", dir);
    YAMD_CHECK(yamd_image_write_file(img_a, png, png_len, NULL, 0));
    YAMD_CHECK(yamd_image_write_file(img_b, png2, png2_len, NULL, 0));
    snprintf(doc_path, sizeof doc_path, "%s/up.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    YAMD_CHECK(imgm6_write_text(doc_path, "x\n"));
    ui = yamd_ui_create(1000, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(png);
        free(png2);
        free(filtered);
        free(filtered2);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    snprintf(app.settings.image_upload_command, sizeof app.settings.image_upload_command,
             "yt-bg-upload --slow");
    app.settings.image_upload_confirmed = 1;
    yamd_app_set_upload_runner(&app, imgm6_async_run, &probe);
    imgm6_frame_n(&app, ui, 2);

    /* Start upload-all: the worker blocks inside the first command; frames
     * keep painting and show the progress bar with its Cancel item. */
    memset(&probe, 0, sizeof probe);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UPLOAD_IMAGES), 1);
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 1);
    YAMD_CHECK_INT(total, 2);
    YAMD_CHECK_INT(done, 0);
    imgm6_spin_wait(&probe.started);
    imgm6_frame_n(&app, ui, 2);
    r = imgm6_status_cancel_rect(ui);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    YAMD_CHECK_STR(probe.command, "yt-bg-upload --slow");
    YAMD_CHECK(strstr(probe.first_path, "a.png") != NULL);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 1);
    YAMD_CHECK_INT(done, 0);

    /* Let the worker finish; flush waits and applies the polled result. */
    probe.release = 1;
    yamd_app_flush_upload(&app);
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 0);
    YAMD_CHECK_INT(probe.calls, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), uploaded);
    YAMD_CHECK(strstr(app.message, "Uploaded 2 images") != NULL);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* Cancel through the status bar's Cancel item while the command is in
     * flight: once the worker returns its result is discarded. */
    memset(&probe, 0, sizeof probe);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UPLOAD_IMAGES), 1);
    imgm6_spin_wait(&probe.started);
    imgm6_frame_n(&app, ui, 2);
    r = imgm6_status_cancel_rect(ui);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    probe.release = 1;
    yamd_app_flush_upload(&app);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(probe.calls, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK(strstr(app.message, "Upload cancelled") != NULL);
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 0);

    /* Upload-rule insert: the local destination appears immediately, then the
     * background command's address replaces it. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
    app.doc.caret = app.doc.anchor = 0;
    app.settings.image_insert_rule = YAMD_IMAGE_UPLOAD;
    snprintf(source, sizeof source, "%s/inbox/new.png", dir);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));
    memset(&probe, 0, sizeof probe);
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, source), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![new](inbox/new.png)");
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 1);
    YAMD_CHECK_INT(total, 1);
    imgm6_spin_wait(&probe.started);
    probe.release = 1;
    yamd_app_flush_upload(&app);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![new](https://cdn.example/new.png)");
    YAMD_CHECK(strstr(app.message, "Uploaded image") != NULL);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![new](inbox/new.png)");

    /* Cancelling a single-file upload while its command runs: the result is
     * discarded and the local destination stays. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
    app.doc.caret = app.doc.anchor = 0;
    memset(&probe, 0, sizeof probe);
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, source), 1);
    imgm6_spin_wait(&probe.started);
    YAMD_CHECK_INT(yamd_app_cancel_upload(&app), 1);
    probe.release = 1;
    yamd_app_flush_upload(&app);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![new](inbox/new.png)");
    YAMD_CHECK(strstr(app.message, "Upload cancelled") != NULL);
    YAMD_CHECK_INT((int)probe.calls, 1);

    /* First upload-rule insert still asks for the command-line confirmation;
     * cancelling inserts nothing and runs nothing. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "", 0));
    app.doc.caret = app.doc.anchor = 0;
    app.settings.image_upload_confirmed = 0;
    memset(&probe, 0, sizeof probe);
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, source), 1);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.upload_confirm_open);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    r = imgm6_dialog_rect(ui, "Run Upload Command", "Cancel");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    YAMD_CHECK_INT(probe.calls, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    app.settings.image_upload_confirmed = 1;
    probe.release = 1;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(png);
    free(png2);
    free(filtered);
    free(filtered2);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-110: upload tool presets and Test upload (FR-IMG-008, docs/03
 * §3.9.13). Preset names round-trip through config.jsonc and unknown values
 * fall back to Custom; each tool supplies its own default command line. The
 * Image Operations panel opens the Upload Settings dialog, where choosing
 * PicGo-Core fills "picgo upload", Save persists preset + command, and Test
 * upload writes a decodable built-in PNG, asks for the one-time command-line
 * confirmation, runs the background upload stub and shows the returned
 * address; editing the command drops the confirmation and asks again (a
 * cancel discards the run); a failed run reports the tool error; a run with
 * the confirmed command succeeds without asking; choosing Custom keeps the
 * edited command; the dialog stays available in read-only documents. */
static void case_img_upload_presets(void) {
    /* FR-IMG-008 */
    char dir[1024], doc_path[1100], cfg[1100], bad_cfg[1100], test_path[1300];
    char expected_msg[1300];
    unsigned char *got = NULL;
    size_t got_len = 0;
    yamd_ui *ui;
    yamd_app app;
    yamd_settings loaded;
    imgm6_upload probe;
    yamd_image_cache *cache;
    cui_rect r;
    int done = 0, total = 0;
    double w = 0.0, h = 0.0;
    static const char *const kUrl = "https://img.example/upload-test.png";
    static const char *const kTestText = "body\n";

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(doc_path, sizeof doc_path, "%s/doc.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(bad_cfg, sizeof bad_cfg, "%s/bad.jsonc", dir);
    YAMD_CHECK(imgm6_write_text(doc_path, kTestText));

    /* Preset table and config parsing. */
    YAMD_CHECK_STR(yamd_upload_preset_name(YAMD_UPLOAD_PRESET_CUSTOM), "custom");
    YAMD_CHECK_STR(yamd_upload_preset_name(YAMD_UPLOAD_PRESET_PICGO_CORE), "picgo-core");
    YAMD_CHECK_STR(yamd_upload_preset_name(YAMD_UPLOAD_PRESET_PICGO), "picgo");
    YAMD_CHECK_STR(yamd_upload_preset_name(YAMD_UPLOAD_PRESET_UPIC), "upic");
    YAMD_CHECK_INT(yamd_upload_preset_from_name("picgo-core"), YAMD_UPLOAD_PRESET_PICGO_CORE);
    YAMD_CHECK_INT(yamd_upload_preset_from_name("picgo"), YAMD_UPLOAD_PRESET_PICGO);
    YAMD_CHECK_INT(yamd_upload_preset_from_name("upic"), YAMD_UPLOAD_PRESET_UPIC);
    YAMD_CHECK_INT(yamd_upload_preset_from_name("custom"), YAMD_UPLOAD_PRESET_CUSTOM);
    YAMD_CHECK_INT(yamd_upload_preset_from_name("bogus"), -1);
    YAMD_CHECK(strstr(yamd_upload_preset_label(YAMD_UPLOAD_PRESET_PICGO_CORE), "PicGo-Core") != NULL);
    YAMD_CHECK_STR(yamd_upload_preset_command(YAMD_UPLOAD_PRESET_CUSTOM), "");
    YAMD_CHECK_STR(yamd_upload_preset_command(YAMD_UPLOAD_PRESET_PICGO_CORE), "picgo upload");
    YAMD_CHECK(strstr(yamd_upload_preset_command(YAMD_UPLOAD_PRESET_PICGO), "upload") != NULL);
    YAMD_CHECK(strstr(yamd_upload_preset_command(YAMD_UPLOAD_PRESET_UPIC), "-u") != NULL);
    YAMD_CHECK(imgm6_write_text(bad_cfg,
                                "{\n  \"image_upload_preset\": \"bogus\",\n"
                                "  \"image_upload_command\": \"tool upload\"\n}\n"));
    YAMD_CHECK_INT(yamd_settings_load(&loaded, bad_cfg), 1);
    YAMD_CHECK_INT(loaded.image_upload_preset, YAMD_UPLOAD_PRESET_CUSTOM);
    YAMD_CHECK_STR(loaded.image_upload_command, "tool upload");

    ui = yamd_ui_create(1000, 760, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    memset(&probe, 0, sizeof probe);
    do { char *dst_p = probe.output; size_t mn = strlen(kUrl); if (mn >= sizeof probe.output) mn = sizeof probe.output - 1; memcpy(dst_p, kUrl, mn); dst_p[mn] = '\0'; } while (0);
    yamd_app_set_upload_runner(&app, imgm6_upload_run, &probe);
    imgm6_frame_n(&app, ui, 2);

    /* The panel gains the Upload settings... entry; opening it closes the
     * panel and initializes preset + command from settings. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(imgm6_panel_rect(ui, "Upload settings...").w > 0.0f);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.image_ops_open);
    YAMD_CHECK(app.shell.upload_settings_open);
    YAMD_CHECK_INT(app.shell.upload_settings_preset, YAMD_UPLOAD_PRESET_CUSTOM);
    YAMD_CHECK_STR(app.shell.upload_settings_command, "");
    YAMD_CHECK(imgm6_upload_rect(ui, "preset").w > 0.0f);
    YAMD_CHECK(imgm6_upload_rect(ui, "command").w > 0.0f);
    YAMD_CHECK(imgm6_upload_rect(ui, "Test upload").w > 0.0f);
    YAMD_CHECK(imgm6_upload_rect(ui, "Save").w > 0.0f);
    YAMD_CHECK(imgm6_upload_rect(ui, "Close").w > 0.0f);

    /* Test upload with an empty command refuses before writing or running. */
    imgm6_upload_click(&app, ui, "Test upload");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_settings_open);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    YAMD_CHECK_INT(probe.calls, 0);
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 0);
    YAMD_CHECK_STR(app.message, "No upload command configured");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kTestText);

    /* Pick PicGo-Core: the default command line fills in. Save persists it. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.upload_settings_open);
    r = imgm6_upload_rect(ui, "preset");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.upload_settings_preset, YAMD_UPLOAD_PRESET_PICGO_CORE);
    YAMD_CHECK_STR(app.shell.upload_settings_command, "picgo upload");
    YAMD_CHECK(app.shell.upload_settings_open);
    imgm6_upload_click(&app, ui, "Save");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_settings_open);
    YAMD_CHECK_STR(app.message, "Upload settings saved");
    YAMD_CHECK_INT(app.settings.image_upload_preset, YAMD_UPLOAD_PRESET_PICGO_CORE);
    YAMD_CHECK_STR(app.settings.image_upload_command, "picgo upload");
    YAMD_CHECK_INT(app.settings.image_upload_confirmed, 0);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.image_upload_preset, YAMD_UPLOAD_PRESET_PICGO_CORE);
    YAMD_CHECK_STR(loaded.image_upload_command, "picgo upload");
    YAMD_CHECK_INT(loaded.image_upload_confirmed, 0);

    /* Test upload: closes the settings dialog, shows the complete command
     * line first, then runs in the background and displays the address. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.upload_settings_command, "picgo upload");
    imgm6_upload_click(&app, ui, "Test upload");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_settings_open);
    YAMD_CHECK(app.shell.upload_confirm_open);
    YAMD_CHECK(strstr(app.shell.upload_confirm_text, "picgo upload") != NULL);
    YAMD_CHECK(strstr(app.shell.upload_confirm_text, "upload-test.png") != NULL);
    YAMD_CHECK_INT(probe.calls, 0);
    r = imgm6_dialog_rect(ui, "Run Upload Command", "Upload");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    yamd_app_flush_upload(&app);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    YAMD_CHECK_INT(probe.calls, 1);
    YAMD_CHECK_STR(probe.command, "picgo upload");
    YAMD_CHECK(strstr(probe.path, "upload-test.png") != NULL);
    snprintf(test_path, sizeof test_path, "%s/upload-test.png", dir);
    YAMD_CHECK(imgm6_file_exists(test_path));
    snprintf(expected_msg, sizeof expected_msg, "Test upload OK: %s", kUrl);
    YAMD_CHECK_STR(app.message, expected_msg);
    YAMD_CHECK_STR(yamd_app_last_upload_url(&app), kUrl);
    YAMD_CHECK_INT(app.settings.image_upload_confirmed, 1);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.image_upload_confirmed, 1);
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kTestText);
    YAMD_CHECK(app.shell.upload_result_open);
    YAMD_CHECK_INT(app.shell.upload_result_ok, 1);
    YAMD_CHECK(strstr(app.shell.upload_result_text, kUrl) != NULL);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 0);
    r = imgm6_result_rect(ui, "Close");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_result_open);

    /* The built-in test image is a complete, decodable 1x1 PNG. */
    got = imgm6_read_file(test_path, &got_len);
    YAMD_CHECK(got != NULL && got_len == 70);
    if (got) {
        static const unsigned char sig[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
        YAMD_CHECK_MEM(got, sig, sizeof sig);
        free(got);
        got = NULL;
    }
    cache = yamd_image_cache_new();
    YAMD_CHECK(cache != NULL);
    if (cache) {
        YAMD_CHECK_INT(yamd_image_cache_set_base_dir(cache, dir), 1);
        YAMD_CHECK_INT(
            yamd_image_cache_size(cache, "upload-test.png", strlen("upload-test.png"), &w, &h),
            1);
        YAMD_CHECK(w == 1.0 && h == 1.0);
        yamd_image_cache_free(cache);
    }

    /* Editing the command drops the confirmation: Save persists the new
     * command and confirmed=false; Test upload asks again, and Cancel runs
     * nothing and clears the previous result address. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.upload_settings_preset, YAMD_UPLOAD_PRESET_PICGO_CORE);
    YAMD_CHECK_STR(app.shell.upload_settings_command, "picgo upload");
    r = imgm6_upload_rect(ui, "command");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_key(&app, ui, CUI_KEY_END);
    cui_input_text(yamd_ui_ctx(ui), " --fast");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.upload_settings_command, "picgo upload --fast");
    imgm6_upload_click(&app, ui, "Save");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_settings_open);
    YAMD_CHECK_STR(app.settings.image_upload_command, "picgo upload --fast");
    YAMD_CHECK_INT(app.settings.image_upload_confirmed, 0);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.image_upload_command, "picgo upload --fast");
    YAMD_CHECK_INT(loaded.image_upload_confirmed, 0);

    probe.calls = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    imgm6_upload_click(&app, ui, "Test upload");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_settings_open);
    YAMD_CHECK(app.shell.upload_confirm_open);
    YAMD_CHECK(strstr(app.shell.upload_confirm_text, "picgo upload --fast") != NULL);
    YAMD_CHECK_STR(yamd_app_last_upload_url(&app), "");
    r = imgm6_dialog_rect(ui, "Run Upload Command", "Cancel");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    YAMD_CHECK_FALSE(app.shell.upload_result_open);
    YAMD_CHECK_INT(probe.calls, 0);
    YAMD_CHECK_STR(app.message, "Upload cancelled");
    YAMD_CHECK_STR(yamd_app_last_upload_url(&app), "");
    YAMD_CHECK_INT(app.settings.image_upload_confirmed, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kTestText);

    /* A failing command reports the tool error after the user confirms. */
    probe.fail = 1;
    probe.calls = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.upload_settings_command, "picgo upload --fast");
    imgm6_upload_click(&app, ui, "Test upload");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.upload_confirm_open);
    r = imgm6_dialog_rect(ui, "Run Upload Command", "Upload");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    yamd_app_flush_upload(&app);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(probe.calls, 1);
    YAMD_CHECK_STR(probe.command, "picgo upload --fast");
    YAMD_CHECK_STR(app.message, "Test upload failed: upload stub failed");
    YAMD_CHECK_STR(yamd_app_last_upload_url(&app), "");
    YAMD_CHECK_INT(app.settings.image_upload_confirmed, 1);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.image_upload_confirmed, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kTestText);
    YAMD_CHECK(app.shell.upload_result_open);
    YAMD_CHECK_INT(app.shell.upload_result_ok, 0);
    YAMD_CHECK(strstr(app.shell.upload_result_text, "Test upload failed") != NULL);
    YAMD_CHECK(strstr(app.shell.upload_result_text, "upload stub failed") != NULL);
    r = imgm6_result_rect(ui, "Close");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_result_open);

    /* The command is now confirmed: the next Test upload runs directly and
     * reports its address without another prompt. The stub's banner before
     * the URL is skipped like PicGo's "[PicGo SUCCESS] <url>" output. */
    probe.fail = 0;
    probe.calls = 0;
    snprintf(probe.output, sizeof probe.output, "[PicGo SUCCESS] %s\n", kUrl);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    imgm6_upload_click(&app, ui, "Test upload");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    yamd_app_flush_upload(&app);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(probe.calls, 1);
    YAMD_CHECK_STR(probe.command, "picgo upload --fast");
    YAMD_CHECK_STR(app.message, expected_msg);
    YAMD_CHECK_STR(yamd_app_last_upload_url(&app), kUrl);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kTestText);
    YAMD_CHECK(app.shell.upload_result_open);
    YAMD_CHECK_INT(app.shell.upload_result_ok, 1);
    YAMD_CHECK(strstr(app.shell.upload_result_text, kUrl) != NULL);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 0);
    r = imgm6_result_rect(ui, "Close");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_result_open);

    /* Choosing Custom keeps the edited command; Close leaves settings as saved. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    r = imgm6_upload_rect(ui, "preset");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_key(&app, ui, CUI_KEY_UP);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.upload_settings_preset, YAMD_UPLOAD_PRESET_CUSTOM);
    YAMD_CHECK_STR(app.shell.upload_settings_command, "picgo upload --fast");
    imgm6_upload_click(&app, ui, "Close");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_settings_open);
    YAMD_CHECK_INT(app.settings.image_upload_preset, YAMD_UPLOAD_PRESET_PICGO_CORE);

    /* Read-only documents still allow configuring and testing the tool. */
    app.doc.readonly_user = 1;
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(imgm6_panel_rect(ui, "Upload settings...").w > 0.0f);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.upload_settings_open);
    imgm6_upload_click(&app, ui, "Close");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_settings_open);
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

typedef struct imgm6_cancel_probe {
    int calls;
    int after;
} imgm6_cancel_probe;

#if defined(_WIN32)
static void imgm6_sleep_ms(int ms) { Sleep((DWORD)ms); }
#endif

static int imgm6_cancel_cb(void *user) {
    imgm6_cancel_probe *c = (imgm6_cancel_probe *)user;
    c->calls++;
    return c->calls >= c->after;
}

#if defined(_WIN32)
/* Runs the upload-rule cancel scenario against the upload_tree fixture in its
 * breakaway mode. Scenario 1 keeps the Job enabled (breakaway may escape the
 * Job in a nested-job host); scenario 2 disables the Job to force the
 * snapshot fallback (the breakaway child is outside any Job). In both cases
 * the late `done` marker must never appear because the snapshot tree sweep
 * terminates the escaped descendant. `expect_escaped` = -1 skips the marker
 * check, 1 requires it (breakaway actually left the Job). */
static void imgm6_run_tree_cancel(char *dir, char *doc_path, char *cfg, char *marker,
                                  char *done_path, char *escaped_path, int expect_escaped) {
    char cmd[1800];
    yamd_app app;
    double deadline, t0;
    int done = 0, total = 0;
    (void)dir;
    remove(marker);
    remove(done_path);
    remove(escaped_path);
    snprintf(cmd, sizeof cmd,
             "\"%s\" --parent-breakaway \"%s\" \"%s\" \"%s\" --ignore=%%s",
             YAMD_UPLOAD_TREE_PATH, marker, done_path, escaped_path);
    YAMD_CHECK(imgm6_write_text(doc_path, "![a](pic.png)\n"));
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    do { char *dst_p = app.settings.image_upload_command; size_t mn = strlen(cmd); if (mn >= sizeof app.settings.image_upload_command) mn = sizeof app.settings.image_upload_command - 1; memcpy(dst_p, cmd, mn); dst_p[mn] = '\0'; } while (0);
    app.settings.image_upload_confirmed = 1;
    YAMD_CHECK_INT(yamd_app_upload_images(&app), 1);
    deadline = yamd_clock_system() + 3.0;
    while (!imgm6_file_exists(marker) && yamd_clock_system() < deadline) {
    }
    YAMD_CHECK(imgm6_file_exists(marker));
    YAMD_CHECK(yamd_clock_system() < deadline);
    YAMD_CHECK_INT(yamd_app_cancel_upload(&app), 1);
    t0 = yamd_clock_system();
    yamd_app_flush_upload(&app);
    YAMD_CHECK(yamd_clock_system() - t0 < 2.0);
    YAMD_CHECK_FALSE(imgm6_file_exists(done_path));
    if (expect_escaped > 0)
        YAMD_CHECK(imgm6_file_exists(escaped_path));
    else if (expect_escaped == 0)
        YAMD_CHECK_FALSE(imgm6_file_exists(escaped_path));
    /* Wait past the child's own 1.2s delay: an unkilled descendant (Job
     * escape that survived both Job and snapshot sweeps) writes done now. */
    imgm6_sleep_ms(1500);
    YAMD_CHECK_FALSE(imgm6_file_exists(done_path));
    YAMD_CHECK_STR(app.message, "Upload cancelled");
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![a](pic.png)\n");
    yamd_app_free(&app);
}

static int imgm6_wait_file(const char *path, double timeout) {
    double deadline = yamd_clock_system() + timeout;
    while (!imgm6_file_exists(path) && yamd_clock_system() < deadline) imgm6_sleep_ms(20);
    return imgm6_file_exists(path);
}

static int imgm6_read_pid(const char *path, unsigned long *out) {
    FILE *f = fopen(path, "rb");
    unsigned long pid = 0;
    if (!f) return 0;
    if (fscanf(f, "%lu", &pid) != 1) pid = 0;
    fclose(f);
    if (out) *out = pid;
    return pid != 0;
}

/* Parent-PID spoof scenario: the root fixture starts its child with
 * PROC_THREAD_ATTRIBUTE_PARENT_PROCESS pointing at the test process, so the
 * child's PPID is outside the tree and it inherits the test's Job instead of
 * the command Job. The child still inherits the root's environment, so the
 * per-command YAMD_UPLOAD_TAG sweep must find and terminate it. */
static void imgm6_run_spoof_cancel(char *doc_path, char *cfg, char *marker, char *done_path,
                                   char *escaped_path) {
    char cmd[1800];
    yamd_app app;
    double t0;
    int done = 0, total = 0;
    remove(marker);
    remove(done_path);
    remove(escaped_path);
    snprintf(cmd, sizeof cmd,
             "\"%s\" --parent-spoof \"%s\" \"%s\" \"%s\" --ignore=%%s",
             YAMD_UPLOAD_TREE_PATH, marker, done_path, escaped_path);
    YAMD_CHECK(imgm6_write_text(doc_path, "![a](pic.png)\n"));
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    do { char *dst_p = app.settings.image_upload_command; size_t mn = strlen(cmd); if (mn >= sizeof app.settings.image_upload_command) mn = sizeof app.settings.image_upload_command - 1; memcpy(dst_p, cmd, mn); dst_p[mn] = '\0'; } while (0);
    app.settings.image_upload_confirmed = 1;
    YAMD_CHECK_INT(yamd_app_upload_images(&app), 1);
    YAMD_CHECK(imgm6_wait_file(marker, 3.0));
    YAMD_CHECK(imgm6_file_exists(escaped_path));
    YAMD_CHECK_INT(yamd_app_cancel_upload(&app), 1);
    t0 = yamd_clock_system();
    yamd_app_flush_upload(&app);
    YAMD_CHECK(yamd_clock_system() - t0 < 2.0);
    YAMD_CHECK_FALSE(imgm6_file_exists(done_path));
    imgm6_sleep_ms(1500);
    YAMD_CHECK_FALSE(imgm6_file_exists(done_path));
    YAMD_CHECK_STR(app.message, "Upload cancelled");
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![a](pic.png)\n");
    yamd_app_free(&app);
}

/* Access-denied retry scenario: Job disabled so termination goes through the
 * OpenProcess path. The seam makes the first open for the child PID fail with
 * ERROR_ACCESS_DENIED; the retry after enabling SeDebugPrivilege must kill it
 * (otherwise it writes `done` after 1.2s). */
static void imgm6_run_pidfile_cancel(char *doc_path, char *cfg, char *marker, char *done_path,
                                     char *pid_path) {
    char cmd[1800];
    yamd_app app;
    double t0;
    unsigned long child_pid = 0;
    int done = 0, total = 0;
    remove(marker);
    remove(done_path);
    remove(pid_path);
    snprintf(cmd, sizeof cmd,
             "\"%s\" --parent-pidfile \"%s\" \"%s\" \"%s\" --ignore=%%s",
             YAMD_UPLOAD_TREE_PATH, marker, done_path, pid_path);
    YAMD_CHECK(imgm6_write_text(doc_path, "![a](pic.png)\n"));
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    do { char *dst_p = app.settings.image_upload_command; size_t mn = strlen(cmd); if (mn >= sizeof app.settings.image_upload_command) mn = sizeof app.settings.image_upload_command - 1; memcpy(dst_p, cmd, mn); dst_p[mn] = '\0'; } while (0);
    app.settings.image_upload_confirmed = 1;
    YAMD_CHECK_INT(yamd_app_upload_images(&app), 1);
    YAMD_CHECK(imgm6_wait_file(marker, 3.0));
    YAMD_CHECK(imgm6_wait_file(pid_path, 1.0));
    YAMD_CHECK(imgm6_read_pid(pid_path, &child_pid));
    YAMD_CHECK_INT(yamd_process_set_deny_open_once(child_pid), 0);
    YAMD_CHECK_INT(yamd_app_cancel_upload(&app), 1);
    t0 = yamd_clock_system();
    yamd_app_flush_upload(&app);
    YAMD_CHECK(yamd_clock_system() - t0 < 2.0);
    YAMD_CHECK_FALSE(imgm6_file_exists(done_path));
    imgm6_sleep_ms(1500);
    YAMD_CHECK_FALSE(imgm6_file_exists(done_path));
    YAMD_CHECK_INT(yamd_process_set_deny_open_once(0), (int)child_pid);
    YAMD_CHECK_STR(app.message, "Upload cancelled");
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![a](pic.png)\n");
    yamd_app_free(&app);
}
#endif

/* TC-IMG-111: upload command line formatting and process control (FR-IMG-008,
 * NFR-SEC-003). `%s` substitutes the quoted path (multiple times), otherwise
 * the path is appended; an empty/missing argument leaves the command; an
 * overlong line is refused. A real child command succeeds and its output is
 * returned; a command exceeding the timeout is terminated and reported as
 * timed out; a cancellation callback terminates a long-running command early
 * and reports it as cancelled. */
static void case_img_upload_process(void) {
    char buf[4096], out[256], err[256], dir[1024], doc_path[1100], cfg[1100], marker[1200];
    char done_path[1200];
    imgm6_cancel_probe probe;
    double t0;
    int rc;
#if defined(_WIN32)
    const char *ok_cmd = "cmd /c echo https://img.example/ok.png";
    const char *slow_cmd = "cmd /c ping -n 6 127.0.0.1 >nul";
#else
    const char *ok_cmd = "printf 'https://img.example/ok.png\\n'";
    const char *slow_cmd = "sleep 5";
#endif

    YAMD_CHECK_INT(yamd_process_format_command("tool upload", "a b.png", buf, sizeof buf), 1);
#if defined(_WIN32)
    YAMD_CHECK_STR(buf, "tool upload \"a b.png\"");
    YAMD_CHECK_INT(
        yamd_process_format_command("tool --file=%s --again=%s", "a b.png", buf, sizeof buf), 1);
    YAMD_CHECK_STR(buf, "tool --file=\"a b.png\" --again=\"a b.png\"");
#else
    YAMD_CHECK_STR(buf, "tool upload 'a b.png'");
    YAMD_CHECK_INT(
        yamd_process_format_command("tool --file=%s --again=%s", "a b.png", buf, sizeof buf), 1);
    YAMD_CHECK_STR(buf, "tool --file='a b.png' --again='a b.png'");
#endif
    YAMD_CHECK_INT(yamd_process_format_command("tool upload", NULL, buf, sizeof buf), 1);
    YAMD_CHECK_STR(buf, "tool upload");
    YAMD_CHECK_INT(yamd_process_format_command("tool upload", "", buf, sizeof buf), 1);
    YAMD_CHECK_STR(buf, "tool upload");
    YAMD_CHECK_INT(yamd_process_format_command("tool", "too-long-path", buf, 8), 0);

    out[0] = '\0';
    err[0] = '\0';
    rc = yamd_process_capture_ex(ok_cmd, NULL, out, sizeof out, err, sizeof err, 3000, NULL, NULL);
    YAMD_CHECK_INT(rc, 0);
    YAMD_CHECK_STR(out, "https://img.example/ok.png");

    t0 = yamd_clock_system();
    err[0] = '\0';
    rc = yamd_process_capture_ex(slow_cmd, NULL, out, sizeof out, err, sizeof err, 80, NULL, NULL);
    YAMD_CHECK(rc != 0);
    YAMD_CHECK(strstr(err, "timed out") != NULL);
    YAMD_CHECK(yamd_clock_system() - t0 < 2.0);

    memset(&probe, 0, sizeof probe);
    probe.after = 1;
    t0 = yamd_clock_system();
    err[0] = '\0';
    rc = yamd_process_capture_ex(slow_cmd, NULL, out, sizeof out, err, sizeof err, 5000,
                                 imgm6_cancel_cb, &probe);
    YAMD_CHECK(rc != 0);
    YAMD_CHECK(probe.calls >= 1);
    YAMD_CHECK(strstr(err, "cancelled") != NULL);
    YAMD_CHECK(yamd_clock_system() - t0 < 2.0);

    /* The default upload runner wires the job's cancel flag into the child
     * process: once the command has started (marker exists), Cancel ends the
     * background job and its whole process tree before the descendant can
     * write its late "done" marker. On Windows run twice: Job Object enabled
     * (explicit breakaway must be refused) and Job Object disabled (fallback
     * snapshot kill must still terminate the escaped descendant). */
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(doc_path, sizeof doc_path, "%s/doc.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(marker, sizeof marker, "%s/started.txt", dir);
    snprintf(done_path, sizeof done_path, "%s/done.txt", dir);
#if defined(_WIN32)
    {
        char escaped_path[1200];
        snprintf(escaped_path, sizeof escaped_path, "%s/escaped.txt", dir);
        YAMD_CHECK_INT(yamd_process_set_job_object(1), 1);
        imgm6_run_tree_cancel(dir, doc_path, cfg, marker, done_path, escaped_path, -1);
        YAMD_CHECK_INT(yamd_process_set_job_object(0), 1);
        /* -1 skips the async `escaped` marker check under nested CI Jobs (same as
         * scenario 1); the cancelled child must still never write `done`. */
        imgm6_run_tree_cancel(dir, doc_path, cfg, marker, done_path, escaped_path, -1);
        YAMD_CHECK_INT(yamd_process_set_job_object(1), 0);

        /* Parent PID spoof + inherited Job escape: the child is outside the
         * tree and Job; the environment tag sweep must kill it. */
        YAMD_CHECK_INT(yamd_process_set_job_object(1), 1);
        imgm6_run_spoof_cancel(doc_path, cfg, marker, done_path, escaped_path);
        YAMD_CHECK_INT(yamd_process_set_job_object(0), 1);
        /* Access-denied retry after enabling SeDebugPrivilege. */
        imgm6_run_pidfile_cancel(doc_path, cfg, marker, done_path, escaped_path);
        YAMD_CHECK_INT(yamd_process_set_job_object(1), 0);
    }
#else
    {
        char cmd[1800];
        double deadline;
        int done = 0, total = 0;
        yamd_app app;
        snprintf(cmd, sizeof cmd, "sh -c 'touch \"%.800s\"; sleep 5; touch \"%.800s\"' sh %%s", marker,
                 done_path);
        YAMD_CHECK(imgm6_write_text(doc_path, "![a](pic.png)\n"));
        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
        do { char *dst_p = app.settings.image_upload_command; size_t mn = strlen(cmd); if (mn >= sizeof app.settings.image_upload_command) mn = sizeof app.settings.image_upload_command - 1; memcpy(dst_p, cmd, mn); dst_p[mn] = '\0'; } while (0);
        app.settings.image_upload_confirmed = 1;
        YAMD_CHECK_INT(yamd_app_upload_images(&app), 1);
        deadline = yamd_clock_system() + 3.0;
        while (!imgm6_file_exists(marker) && yamd_clock_system() < deadline) {
        }
        YAMD_CHECK(imgm6_file_exists(marker));
        YAMD_CHECK_INT(yamd_app_cancel_upload(&app), 1);
        t0 = yamd_clock_system();
        yamd_app_flush_upload(&app);
        YAMD_CHECK(yamd_clock_system() - t0 < 2.0);
        YAMD_CHECK_FALSE(imgm6_file_exists(done_path));
        YAMD_CHECK_STR(app.message, "Upload cancelled");
        YAMD_CHECK_INT(yamd_app_upload_progress(&app, &done, &total), 0);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![a](pic.png)\n");
        yamd_app_free(&app);
    }
#endif

    /* The first-run preview uses the same formatter: a %s command shows the
     * quoted image path in place of the placeholder. */
    {
        yamd_app preview;
        yamd_app_init(&preview);
        do { char *dst_p = preview.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof preview.settings_path) mn = sizeof preview.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&preview, doc_path), 1);
        snprintf(preview.settings.image_upload_command,
                 sizeof preview.settings.image_upload_command, "tool --file=%%s");
        preview.settings.image_upload_confirmed = 0;
        YAMD_CHECK_INT(yamd_app_upload_images(&preview), 1);
        YAMD_CHECK(preview.shell.upload_confirm_open);
        YAMD_CHECK(strstr(preview.shell.upload_confirm_text, "tool --file=") != NULL);
        YAMD_CHECK(strstr(preview.shell.upload_confirm_text, "pic.png") != NULL);
        YAMD_CHECK(strstr(preview.shell.upload_confirm_text, "%s") == NULL);
        preview.shell.upload_confirm_open = false;
        yamd_app_free(&preview);
    }
    yamd_test_temp_cleanup(dir);
}


typedef struct imgm6_ipic_fake {
    int calls;
    char launched[4096];
    char url_value[512];
    int omit_url;
    int no_callback;
} imgm6_ipic_fake;

static int imgm6_ipic_socket_ready(void) {
#if defined(_WIN32)
    static int started = 0;
    if (!started) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 0;
        started = 1;
    }
#endif
    return 1;
}

static int imgm6_ipic_send_callback(int port, const char *query, char *err, size_t err_cap) {
    char request[2048];
    int n;
#if defined(_WIN32)
    SOCKET s;
#else
    int s;
#endif
    struct sockaddr_in addr;
    if (!imgm6_ipic_socket_ready()) return 0;
    n = snprintf(request, sizeof request,
                 "GET /ipic-result?%s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\n"
                 "Connection: close\r\n\r\n",
                 query, port);
    if (n <= 0 || (size_t)n >= sizeof request) {
        if (err && err_cap) snprintf(err, err_cap, "test request too long");
        return 0;
    }
#if defined(_WIN32)
    s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        if (err && err_cap) snprintf(err, err_cap, "test socket failed");
        return 0;
    }
#else
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        if (err && err_cap) snprintf(err, err_cap, "test socket failed");
        return 0;
    }
#endif
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&addr, (int)sizeof addr) != 0) {
        if (err && err_cap) snprintf(err, err_cap, "test connect failed");
#if defined(_WIN32)
        closesocket(s);
#else
        close(s);
#endif
        return 0;
    }
    (void)send(s, request, (int)strlen(request), 0);
#if defined(_WIN32)
    closesocket(s);
#else
    close(s);
#endif
    return 1;
}

static int imgm6_ipic_launch(void *user, const char *url, char *err, size_t err_cap) {
    imgm6_ipic_fake *f = (imgm6_ipic_fake *)user;
    const char *p, *amp, *cb;
    char path_query[1024], query[2048];
    size_t n;
    int port;
    f->calls++;
    do { char *dst_p = f->launched; size_t mn = strlen(url ? url : ""); if (mn >= sizeof f->launched) mn = sizeof f->launched - 1; memcpy(dst_p, url ? url : "", mn); dst_p[mn] = '\0'; } while (0);
    p = strstr(f->launched, "iPic:///upload?filePath=");
    if (!p) {
        if (err && err_cap) snprintf(err, err_cap, "test launcher got no iPic URL");
        return -1;
    }
    p += strlen("iPic:///upload?filePath=");
    amp = strchr(p, '&');
    n = amp ? (size_t)(amp - p) : strlen(p);
    if (n >= sizeof path_query) n = sizeof path_query - 1;
    memcpy(path_query, p, n);
    path_query[n] = '\0';
    if (f->no_callback) return 0;
    cb = strstr(f->launched, "&callback=http://127.0.0.1:");
    if (!cb) {
        if (err && err_cap) snprintf(err, err_cap, "test launcher got no callback URL");
        return -1;
    }
    port = (int)strtol(cb + strlen("&callback=http://127.0.0.1:"), NULL, 10);
    if (f->omit_url)
        snprintf(query, sizeof query, "filePath=%s", path_query);
    else
        snprintf(query, sizeof query, "filePath=%s&url=%s", path_query, f->url_value);
    if (!imgm6_ipic_send_callback(port, query, err, err_cap)) return -1;
    return 0;
}

/* TC-IMG-112: built-in iPic URL-scheme bridge (FR-IMG-008). The iPic preset
 * has no command; the bridge percent-encodes the path, opens iPic via its
 * URL scheme with a localhost callback, waits for the callback request,
 * percent-decodes the returned address and responds; missing url, timeout and
 * cancel paths fail cleanly; the preset appears in config/UI, disables the
 * command field, previews the iPic URL and uploads through the default runner
 * end to end with a fake launcher. */
static void case_img_ipic_bridge(void) {
    /* FR-IMG-008 */
    char enc[512], url[2048], out[512], err[256], dir[1024], doc_path[1100], cfg[1100];
    char launched_url[4096];
    imgm6_ipic_fake fake;
    imgm6_cancel_probe cancel;
    yamd_settings loaded;
    double t0;
    int rc;
    yamd_ui *ui;
    yamd_app app;
    cui_rect r;

    YAMD_CHECK_INT(yamd_ipic_urlencode("/Users/me/a b&c?#.png", enc, sizeof enc), 1);
    YAMD_CHECK_STR(enc, "/Users/me/a%20b%26c%3F%23.png");
    YAMD_CHECK_INT(yamd_ipic_build_url("/tmp/my pic.png",
                                       "http://127.0.0.1:1234/ipic-result", url, sizeof url),
                   1);
    YAMD_CHECK_STR(url,
                   "iPic:///upload?filePath=/tmp/my%20pic.png&callback=http://127.0.0.1:1234/"
                   "ipic-result");
#if defined(__APPLE__)
    YAMD_CHECK_INT(yamd_ipic_available(), 1);
#else
    YAMD_CHECK_INT(yamd_ipic_available(), 0);
#endif
    YAMD_CHECK_STR(yamd_upload_preset_name(YAMD_UPLOAD_PRESET_IPIC), "ipic");
    YAMD_CHECK_INT(yamd_upload_preset_from_name("ipic"), YAMD_UPLOAD_PRESET_IPIC);
    YAMD_CHECK_STR(yamd_upload_preset_command(YAMD_UPLOAD_PRESET_IPIC), "");
    YAMD_CHECK(strstr(yamd_upload_preset_label(YAMD_UPLOAD_PRESET_IPIC), "iPic") != NULL);

    memset(&fake, 0, sizeof fake);
    do { char *dst_p = fake.url_value; size_t mn = strlen("https%3A%2F%2Fimg.example%2Fipic%2520x.png%3Fa%3D1%26b%3D2"); if (mn >= sizeof fake.url_value) mn = sizeof fake.url_value - 1; memcpy(dst_p, "https%3A%2F%2Fimg.example%2Fipic%2520x.png%3Fa%3D1%26b%3D2", mn); dst_p[mn] = '\0'; } while (0);
    yamd_ipic_set_launcher(imgm6_ipic_launch, &fake);
    rc = yamd_ipic_upload("/tmp/my pic&.png", out, sizeof out, err, sizeof err, 3000, NULL, NULL);
    YAMD_CHECK_INT(rc, 0);
    YAMD_CHECK_STR(out, "https://img.example/ipic%20x.png?a=1&b=2");
    YAMD_CHECK_INT(fake.calls, 1);
    YAMD_CHECK(strstr(fake.launched,
                      "iPic:///upload?filePath=/tmp/my%20pic%26.png&callback=http://127.0.0.1:"));

    memset(&fake, 0, sizeof fake);
    fake.omit_url = 1;
    out[0] = 'x';
    err[0] = '\0';
    rc = yamd_ipic_upload("/tmp/a.png", out, sizeof out, err, sizeof err, 3000, NULL, NULL);
    YAMD_CHECK(rc != 0);
    YAMD_CHECK_STR(out, "");
    YAMD_CHECK(strstr(err, "did not return an image address") != NULL);

    memset(&fake, 0, sizeof fake);
    fake.no_callback = 1;
    t0 = yamd_clock_system();
    err[0] = '\0';
    rc = yamd_ipic_upload("/tmp/a.png", out, sizeof out, err, sizeof err, 80, NULL, NULL);
    YAMD_CHECK(rc != 0);
    YAMD_CHECK(strstr(err, "timed out") != NULL);
    YAMD_CHECK(yamd_clock_system() - t0 < 2.0);

    memset(&fake, 0, sizeof fake);
    fake.no_callback = 1;
    memset(&cancel, 0, sizeof cancel);
    cancel.after = 1;
    t0 = yamd_clock_system();
    err[0] = '\0';
    rc = yamd_ipic_upload("/tmp/a.png", out, sizeof out, err, sizeof err, 5000,
                          imgm6_cancel_cb, &cancel);
    YAMD_CHECK(rc != 0);
    YAMD_CHECK(cancel.calls >= 1);
    YAMD_CHECK(strstr(err, "cancelled") != NULL);
    YAMD_CHECK(yamd_clock_system() - t0 < 2.0);

    yamd_ipic_set_launcher(NULL, NULL);
#if !defined(__APPLE__)
    err[0] = '\0';
    rc = yamd_ipic_upload("/tmp/a.png", out, sizeof out, err, sizeof err, 300, NULL, NULL);
    YAMD_CHECK(rc != 0);
    YAMD_CHECK(strstr(err, "only available on macOS") != NULL);
#endif

    /* Default runner end to end: upload all replaces the document path with
     * the address iPic returned over the callback. */
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(doc_path, sizeof doc_path, "%s/doc.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    YAMD_CHECK(imgm6_write_text(doc_path, "![a](pic.png)\n"));
    memset(&fake, 0, sizeof fake);
    do { char *dst_p = fake.url_value; size_t mn = strlen("https%3A%2F%2Fimg.example%2Fipic.png"); if (mn >= sizeof fake.url_value) mn = sizeof fake.url_value - 1; memcpy(dst_p, "https%3A%2F%2Fimg.example%2Fipic.png", mn); dst_p[mn] = '\0'; } while (0);
    yamd_ipic_set_launcher(imgm6_ipic_launch, &fake);
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    app.settings.image_upload_preset = YAMD_UPLOAD_PRESET_IPIC;
    app.settings.image_upload_command[0] = '\0';
    app.settings.image_upload_confirmed = 1;
    YAMD_CHECK_INT(yamd_app_upload_images(&app), 1);
    yamd_app_flush_upload(&app);
    YAMD_CHECK_INT(fake.calls, 1);
    YAMD_CHECK(strstr(fake.launched, "iPic:///upload?filePath=") != NULL);
    YAMD_CHECK(strstr(fake.launched, "pic.png") != NULL);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "![a](https://img.example/ipic.png)\n");
    YAMD_CHECK_STR(app.message, "Uploaded 1 image");
    YAMD_CHECK_INT(yamd_app_upload_progress(&app, NULL, NULL), 0);
    yamd_app_free(&app);

    /* UI: choose iPic in Upload Settings, the command field is empty/disabled,
     * Save persists "ipic" + empty command, and Test upload previews the iPic
     * URL in the first-run confirmation. */
    ui = yamd_ui_create(1000, 760, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_ipic_set_launcher(NULL, NULL);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    r = imgm6_upload_rect(ui, "preset");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.upload_settings_preset, YAMD_UPLOAD_PRESET_IPIC);
    YAMD_CHECK_STR(app.shell.upload_settings_command, "");
    r = imgm6_upload_rect(ui, "command");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f) {
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        cui_input_text(yamd_ui_ctx(ui), "typed");
        imgm6_frame_n(&app, ui, 2);
    }
    YAMD_CHECK_STR(app.shell.upload_settings_command, "");
    imgm6_upload_click(&app, ui, "Save");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_settings_open);
    YAMD_CHECK_STR(app.message, "Upload settings saved");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.image_upload_preset, YAMD_UPLOAD_PRESET_IPIC);
    YAMD_CHECK_STR(loaded.image_upload_command, "");

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_IMAGE_OPS), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_panel_click(&app, ui, "Upload settings...");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.upload_settings_preset, YAMD_UPLOAD_PRESET_IPIC);
    imgm6_upload_click(&app, ui, "Test upload");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.upload_confirm_open);
    do { char *dst_p = launched_url; size_t mn = strlen(app.shell.upload_confirm_text); if (mn >= sizeof launched_url) mn = sizeof launched_url - 1; memcpy(dst_p, app.shell.upload_confirm_text, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK(strstr(launched_url, "iPic URL scheme: iPic:///upload?filePath=") != NULL);
    YAMD_CHECK(strstr(launched_url, "upload-test.png") != NULL);
    YAMD_CHECK(strstr(launched_url, "callback=http://127.0.0.1:<port>/ipic-result") != NULL);
    r = imgm6_dialog_rect(ui, "Run Upload Command", "Cancel");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        imgm6_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    YAMD_CHECK_STR(app.message, "Upload cancelled");
    yamd_ipic_set_launcher(NULL, NULL);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-113: copy/move all images also downloads referenced remote images
 * (FR-IMG-007). Unique remote URLs are fetched once through the injected
 * fetcher, saved into the target folder with an extension sniffed from the
 * bytes and a free suffix on collision, and rewritten in the same undo step;
 * fetch failures and non-image responses are skipped and counted; disabling
 * remote images leaves remote references untouched without fetching; a move
 * still downloads remote images while moving local files. */
typedef struct imgm6_remote_fake {
    const unsigned char *png;
    size_t png_len;
    const unsigned char *gif;
    size_t gif_len;
    int calls;
    char seen[8][256];
} imgm6_remote_fake;

static int imgm6_remote_fetch(void *user, const char *url, unsigned char **data, size_t *len) {
    imgm6_remote_fake *f = (imgm6_remote_fake *)user;
    if (f->calls < 8) snprintf(f->seen[f->calls], sizeof f->seen[0], "%s", url);
    f->calls++;
    *data = NULL;
    *len = 0;
    if (strcmp(url, "https://example.com/pics/remote.png?v=1.2") == 0) {
        *data = (unsigned char *)malloc(f->png_len);
        if (!*data) return -1;
        memcpy(*data, f->png, f->png_len);
        *len = f->png_len;
        return 0;
    }
    if (strcmp(url, "https://cdn.example/pics/second") == 0) {
        *data = (unsigned char *)malloc(f->gif_len);
        if (!*data) return -1;
        memcpy(*data, f->gif, f->gif_len);
        *len = f->gif_len;
        return 0;
    }
    if (strcmp(url, "https://example.com/notimage.txt") == 0) {
        const char *txt = "not an image";
        *len = strlen(txt);
        *data = (unsigned char *)malloc(*len);
        if (!*data) return -1;
        memcpy(*data, txt, *len);
        return 0;
    }
    return -1; /* bad.example and anything else */
}

static void case_img_download_remote(void) {
    /* FR-IMG-007 */
    char dir[1024], doc_path[1100], assets[1200], dest[1300], target[1200], err[256];
    char local_path[1300];
    static const unsigned char gif[] = {
        0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x01, 0x00, 0x01, 0x00, 0x80, 0x00,
        0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x21, 0xF9, 0x04, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x2C, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00,
        0x00, 0x02, 0x02, 0x44, 0x01, 0x00, 0x3B
    };
    unsigned char *png, *png2, *filtered = NULL, *filtered2 = NULL, *got = NULL;
    size_t png_len = 0, png2_len = 0, got_len = 0;
    yamd_doc doc;
    yamd_settings settings;
    yamd_image_reloc_report rep;
    imgm6_remote_fake fake;
    const char *src =
        "![a](https://example.com/pics/remote.png?v=1.2)\n"
        "![b](https://example.com/pics/remote.png?v=1.2)\n"
        "![c](https://cdn.example/pics/second)\n"
        "![d](https://bad.example/missing.png)\n"
        "![e](https://example.com/notimage.txt)\n"
        "![f](pics/local.png)\n";
    const char *want =
        "![a](assets/remote-1.png)\n"
        "![b](assets/remote-1.png)\n"
        "![c](assets/second.gif)\n"
        "![d](https://bad.example/missing.png)\n"
        "![e](https://example.com/notimage.txt)\n"
        "![f](assets/local.png)\n";

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    png2 = imgm6_png_dim(40, 30, &filtered2, &png2_len);
    YAMD_CHECK(png != NULL && png2 != NULL);
    if (!png || !png2) {
        free(png);
        free(png2);
        free(filtered);
        free(filtered2);
        yamd_test_temp_cleanup(dir);
        return;
    }
    snprintf(doc_path, sizeof doc_path, "%s/doc.md", dir);
    snprintf(assets, sizeof assets, "%s/assets", dir);
    snprintf(local_path, sizeof local_path, "%s/pics/local.png", dir);
    YAMD_CHECK(yamd_image_write_file(local_path, png2, png2_len, NULL, 0));
    /* A different file already owns assets/remote.png: the download picks a
     * free suffix. */
    snprintf(dest, sizeof dest, "%s/remote.png", assets);
    YAMD_CHECK(yamd_image_write_file(dest, (const unsigned char *)"keep", 4, NULL, 0));

    settings.image_path_relative = 1; /* then defaults */
    yamd_settings_defaults(&settings);
    settings.image_path_relative = 1;
    settings.image_path_dot_prefix = 0;
    settings.remote_images = 1;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_path(&doc, doc_path));
    YAMD_CHECK(yamd_doc_set_text(&doc, src, strlen(src)));

    memset(&fake, 0, sizeof fake);
    fake.png = png;
    fake.png_len = png_len;
    fake.gif = gif;
    fake.gif_len = sizeof gif;
    /* Non-http(s) input is rejected before any fetcher runs. */
    got = (unsigned char *)&fake;
    got_len = 99;
    YAMD_CHECK(yamd_image_fetch_bytes("file:///tmp/x.png", imgm6_remote_fetch, &fake, &got,
                                      &got_len) != 0);
    YAMD_CHECK(got == NULL && got_len == 0 && fake.calls == 0);
    got = NULL;
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_image_relocate_all_ex(&doc, doc_path, dir, assets, 0, &settings,
                                              imgm6_remote_fetch, &fake, &rep, err, sizeof err),
                   1);
    YAMD_CHECK_INT(rep.downloaded, 2);
    YAMD_CHECK_INT(rep.failed, 2);
    YAMD_CHECK_INT(rep.copied, 1);
    YAMD_CHECK_INT(rep.moved, 0);
    YAMD_CHECK_INT(rep.skipped, 0);
    YAMD_CHECK_INT(rep.rewritten, 4);
    YAMD_CHECK_INT(fake.calls, 4);
    YAMD_CHECK_STR(fake.seen[0], "https://example.com/pics/remote.png?v=1.2");
    YAMD_CHECK_STR(yamd_doc_text(&doc), want);
    snprintf(dest, sizeof dest, "%s/remote.png", assets);
    got = imgm6_read_file(dest, &got_len);
    YAMD_CHECK(got != NULL && got_len == 4 && memcmp(got, "keep", 4) == 0);
    free(got);
    got = NULL;
    snprintf(dest, sizeof dest, "%s/remote-1.png", assets);
    got = imgm6_read_file(dest, &got_len);
    YAMD_CHECK(got != NULL && got_len == png_len && memcmp(got, png, png_len) == 0);
    free(got);
    got = NULL;
    snprintf(dest, sizeof dest, "%s/second.gif", assets);
    got = imgm6_read_file(dest, &got_len);
    YAMD_CHECK(got != NULL && got_len == sizeof gif && memcmp(got, gif, sizeof gif) == 0);
    free(got);
    got = NULL;
    snprintf(dest, sizeof dest, "%s/local.png", assets);
    YAMD_CHECK(imgm6_file_exists(dest));
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), src);

    /* Remote access off: no fetch, remote references untouched, local still
     * copied. */
    settings.remote_images = 0;
    memset(&fake, 0, sizeof fake);
    fake.png = png;
    fake.png_len = png_len;
    fake.gif = gif;
    fake.gif_len = sizeof gif;
    snprintf(target, sizeof target, "%s/off", dir);
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_image_relocate_all_ex(&doc, doc_path, dir, target, 0, &settings,
                                              imgm6_remote_fetch, &fake, &rep, err, sizeof err),
                   1);
    YAMD_CHECK_INT(fake.calls, 0);
    YAMD_CHECK_INT(rep.downloaded, 0);
    YAMD_CHECK_INT(rep.failed, 0);
    YAMD_CHECK_INT(rep.copied, 1);
    YAMD_CHECK_INT(rep.rewritten, 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc),
                   "![a](https://example.com/pics/remote.png?v=1.2)\n"
                   "![b](https://example.com/pics/remote.png?v=1.2)\n"
                   "![c](https://cdn.example/pics/second)\n"
                   "![d](https://bad.example/missing.png)\n"
                   "![e](https://example.com/notimage.txt)\n"
                   "![f](off/local.png)\n");
    snprintf(dest, sizeof dest, "%s/remote.png", target);
    YAMD_CHECK_FALSE(imgm6_file_exists(dest));
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), src);

    /* Move all: a remote-only document downloads into the target folder even
     * though there is no local source to remove. */
    settings.remote_images = 1;
    memset(&fake, 0, sizeof fake);
    fake.png = png;
    fake.png_len = png_len;
    fake.gif = gif;
    fake.gif_len = sizeof gif;
    YAMD_CHECK(yamd_doc_set_text(&doc, "![r](https://example.com/pics/remote.png?v=1.2)\n",
                                 strlen("![r](https://example.com/pics/remote.png?v=1.2)\n")));
    snprintf(target, sizeof target, "%s/moved", dir);
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_image_relocate_all_ex(&doc, doc_path, dir, target, 1, &settings,
                                              imgm6_remote_fetch, &fake, &rep, err, sizeof err),
                   1);
    YAMD_CHECK_INT(rep.downloaded, 1);
    YAMD_CHECK_INT(rep.moved, 0);
    YAMD_CHECK_INT(rep.failed, 0);
    YAMD_CHECK_INT(rep.rewritten, 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "![r](moved/remote.png)\n");
    snprintf(dest, sizeof dest, "%s/remote.png", target);
    YAMD_CHECK(imgm6_file_exists(dest));
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "![r](https://example.com/pics/remote.png?v=1.2)\n");

    yamd_doc_free(&doc);
    free(png);
    free(png2);
    free(filtered);
    free(filtered2);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-115: Preferences dialog's Image page (FR-IMG-002/004/008). The
 * File > Preferences... command (Ctrl+,) opens a modal prefilled from
 * yamd_settings; controls expose remote images, the insert rule, default
 * image folder, relative/./ path style and upload tool/command. Close and Esc
 * discard edits; Save validates, applies the remote switch, persists every
 * field to config.jsonc and resets upload confirmation when the command
 * changes. Preferences remain available in read-only documents. */
static void case_img_preferences_page(void) {
    char dir[1024], cfg[1100], folder[1200], old_folder[1200];
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    cui_ctx *ctx;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(old_folder, sizeof old_folder, "%s/initial-assets", dir);
    snprintf(folder, sizeof folder, "%s/newpics", dir);
    ui = yamd_ui_create(900, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    yamd_settings_defaults(&app.settings);
    app.settings.remote_images = 0;
    app.settings.image_insert_rule = YAMD_IMAGE_KEEP;
    do { char *dst_p = app.settings.image_folder; size_t mn = strlen(old_folder); if (mn >= sizeof app.settings.image_folder) mn = sizeof app.settings.image_folder - 1; memcpy(dst_p, old_folder, mn); dst_p[mn] = '\0'; } while (0);
    app.settings.image_path_relative = 0;
    app.settings.image_path_dot_prefix = 1;
    app.settings.image_upload_preset = YAMD_UPLOAD_PRESET_PICGO;
    snprintf(app.settings.image_upload_command, sizeof app.settings.image_upload_command,
             "old --upload");
    app.settings.image_upload_confirmed = 1;
    YAMD_CHECK_INT(yamd_settings_save(&app.settings, cfg), 1);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "doc\n", 4));
    imgm6_frame_n(&app, ui, 2);

    /* Open from the command, prefilled from settings. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    YAMD_CHECK(app.shell.preferences_open);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_page, YAMD_PREF_PAGE_GENERAL);
    imgm6_pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    YAMD_CHECK_INT(app.shell.preferences_remote_images, 0);
    YAMD_CHECK_INT(app.shell.preferences_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(app.shell.preferences_folder, old_folder);
    YAMD_CHECK_INT(app.shell.preferences_relative, 0);
    YAMD_CHECK_INT(app.shell.preferences_dot_prefix, 1);
    YAMD_CHECK_INT(app.shell.preferences_upload_preset, YAMD_UPLOAD_PRESET_PICGO);
    YAMD_CHECK_STR(app.shell.preferences_upload_command, "old --upload");
    YAMD_CHECK(imgm6_pref_rect(ui, "preferences-nav").w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect_xor(ui, "Image", 0x4A570005u).w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect_xor(ui, "Remote images", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect(ui, "insert-rule").w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect(ui, "image-folder").w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect_xor(ui, "Relative paths", 0xC0EC0001u).w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect_xor(ui, "./ prefix", 0xC0EC0001u).w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect(ui, "upload-tool").w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect(ui, "upload-command").w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect(ui, "Close").w > 0.0f);
    YAMD_CHECK(imgm6_pref_rect(ui, "Save").w > 0.0f);

    /* Edit many fields, then Close: the settings and config are untouched. */
    imgm6_pref_click_xor(&app, ui, "Remote images", 0x5D17C002u);
    YAMD_CHECK_INT(app.shell.preferences_remote_images, 1);
    imgm6_pref_click_xor(&app, ui, "Relative paths", 0xC0EC0001u);
    YAMD_CHECK_INT(app.shell.preferences_relative, 1);
    imgm6_pref_click_xor(&app, ui, "./ prefix", 0xC0EC0001u);
    YAMD_CHECK_INT(app.shell.preferences_dot_prefix, 0);
    imgm6_pref_click(&app, ui, "insert-rule");
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_rule, YAMD_IMAGE_COPY);
    imgm6_pref_click(&app, ui, "upload-tool");
    imgm6_key(&app, ui, CUI_KEY_UP);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_upload_preset, YAMD_UPLOAD_PRESET_PICGO_CORE);
    YAMD_CHECK_STR(app.shell.preferences_upload_command, "picgo upload");
    imgm6_pref_replace(&app, ui, "image-folder", folder);
    YAMD_CHECK_STR(app.shell.preferences_folder, folder);
    imgm6_pref_replace(&app, ui, "upload-command", "picgo upload --fast");
    YAMD_CHECK_STR(app.shell.preferences_upload_command, "picgo upload --fast");
    imgm6_pref_click(&app, ui, "Close");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(app.settings.remote_images, 0);
    YAMD_CHECK_INT(app.settings.image_insert_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(app.settings.image_folder, old_folder);
    YAMD_CHECK_INT(app.settings.image_path_relative, 0);
    YAMD_CHECK_INT(app.settings.image_path_dot_prefix, 1);
    YAMD_CHECK_INT(app.settings.image_upload_preset, YAMD_UPLOAD_PRESET_PICGO);
    YAMD_CHECK_STR(app.settings.image_upload_command, "old --upload");
    YAMD_CHECK_INT(app.settings.image_upload_confirmed, 1);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.image_insert_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(loaded.image_folder, old_folder);

    /* Reopening reloads the persisted values; make the real edits and Save. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    YAMD_CHECK_INT(app.shell.preferences_remote_images, 0);
    YAMD_CHECK_INT(app.shell.preferences_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(app.shell.preferences_folder, old_folder);
    YAMD_CHECK_INT(app.shell.preferences_relative, 0);
    YAMD_CHECK_INT(app.shell.preferences_dot_prefix, 1);
    YAMD_CHECK_INT(app.shell.preferences_upload_preset, YAMD_UPLOAD_PRESET_PICGO);
    YAMD_CHECK_STR(app.shell.preferences_upload_command, "old --upload");

    imgm6_pref_click_xor(&app, ui, "Remote images", 0x5D17C002u);
    imgm6_pref_click_xor(&app, ui, "Relative paths", 0xC0EC0001u);
    imgm6_pref_click_xor(&app, ui, "./ prefix", 0xC0EC0001u);
    imgm6_pref_click(&app, ui, "insert-rule");
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    imgm6_pref_replace(&app, ui, "image-folder", folder);
    imgm6_pref_click(&app, ui, "upload-tool");
    imgm6_key(&app, ui, CUI_KEY_UP);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.preferences_upload_command, "picgo upload");
    imgm6_pref_replace(&app, ui, "upload-command", "picgo upload --fast");
    imgm6_pref_click(&app, ui, "Save");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.message, "Preferences saved");
    YAMD_CHECK_INT(app.settings.remote_images, 1);
    YAMD_CHECK_INT(app.settings.image_insert_rule, YAMD_IMAGE_COPY);
    YAMD_CHECK_STR(app.settings.image_folder, folder);
    YAMD_CHECK_INT(app.settings.image_path_relative, 1);
    YAMD_CHECK_INT(app.settings.image_path_dot_prefix, 0);
    YAMD_CHECK_INT(app.settings.image_upload_preset, YAMD_UPLOAD_PRESET_PICGO_CORE);
    YAMD_CHECK_STR(app.settings.image_upload_command, "picgo upload --fast");
    YAMD_CHECK_INT(app.settings.image_upload_confirmed, 0);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.remote_images, 1);
    YAMD_CHECK_INT(loaded.image_insert_rule, YAMD_IMAGE_COPY);
    YAMD_CHECK_STR(loaded.image_folder, folder);
    YAMD_CHECK_INT(loaded.image_path_relative, 1);
    YAMD_CHECK_INT(loaded.image_path_dot_prefix, 0);
    YAMD_CHECK_INT(loaded.image_upload_preset, YAMD_UPLOAD_PRESET_PICGO_CORE);
    YAMD_CHECK_STR(loaded.image_upload_command, "picgo upload --fast");
    YAMD_CHECK_INT(loaded.image_upload_confirmed, 0);

    /* Esc discards edits and closes the modal. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    imgm6_pref_click_xor(&app, ui, "Remote images", 0x5D17C002u);
    YAMD_CHECK_INT(app.shell.preferences_remote_images, 0);
    imgm6_key(&app, ui, CUI_KEY_ESCAPE);
    imgm6_frame_n(&app, ui, 1);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_INT(app.settings.remote_images, 1);
    YAMD_CHECK_STR(app.settings.image_upload_command, "picgo upload --fast");

    /* Ctrl+, opens the dialog; Preferences stays available in read-only. */
    {
        yamd_shell_command cmd;
        cui_input_key(ctx, CUI_KEY_COMMA, true, CUI_MOD_PRIMARY);
        cui_input_key(ctx, CUI_KEY_COMMA, false, CUI_MOD_PRIMARY);
        cmd = imgm6_frame(&app, ui);
        YAMD_CHECK_INT(cmd, YAMD_CMD_PREFERENCES);
        YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
        imgm6_frame_n(&app, ui, 2);
        cui_input_key(ctx, CUI_KEY_NONE, false, 0);
        YAMD_CHECK(app.shell.preferences_open);
    }
    imgm6_pref_click(&app, ui, "Close");
    imgm6_frame_n(&app, ui, 1);
    app.doc.readonly_user = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    YAMD_CHECK(app.shell.preferences_open);
    imgm6_frame_n(&app, ui, 1);
    imgm6_pref_click(&app, ui, "Close");
    imgm6_frame_n(&app, ui, 1);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-116: document-level image overrides (FR-IMG-002, FR-MD-014). Front
 * matter keys yamd-image-rule, typora-copy-images-to, yamd-image-relative-path
 * and yamd-image-dot-prefix override global image insertion settings for one
 * document. The Preferences Image page gets a scope select (global defaults /
 * this document), keeps each scope's working values while switching, disables
 * global-only controls in document scope, saves overrides in one undo step
 * while preserving other front matter lines, and clears them again. Insertion
 * uses the effective document settings (copy into the document folder with ./
 * prefix) and falls back to global settings after clearing. */
static void case_img_doc_overrides(void) {
    /* FR-IMG-002, FR-MD-014 */
    char dir[1024], cfg[1100], doc_path[1100], folder[1200], global_folder[1200];
    char src_a[1200], src_b[1200], docpic_a[1300], docpic_b[1300], gpic_a[1300], gpic_b[1300];
    char want[4096], clear_want[2048];
    const char *initial = "---\ntitle: Keep me\n---\n\nBody\n";
    unsigned char *png, *filtered = NULL;
    size_t png_len = 0;
    yamd_doc doc;
    yamd_image_doc_settings ov;
    yamd_settings global, loaded;
    yamd_ui *ui;
    yamd_app app;
    const char *text;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(doc_path, sizeof doc_path, "%s/notes.md", dir);
    snprintf(folder, sizeof folder, "%s/docpics", dir);
    snprintf(global_folder, sizeof global_folder, "%s/globalpics", dir);
    snprintf(src_a, sizeof src_a, "%s/src/a.png", dir);
    snprintf(src_b, sizeof src_b, "%s/src/b.png", dir);
    snprintf(docpic_a, sizeof docpic_a, "%s/docpics/a.png", dir);
    snprintf(docpic_b, sizeof docpic_b, "%s/docpics/b.png", dir);
    snprintf(gpic_a, sizeof gpic_a, "%s/globalpics/a.png", dir);
    snprintf(gpic_b, sizeof gpic_b, "%s/globalpics/b.png", dir);

    /* ---- service: parse, effective merge, setter, preserve/clear ---- */
    {
        const char *fm1 =
            "---\nyamd-image-rule: keep\ntypora-copy-images-to: \"docpics\"\n"
            "yamd-image-relative-path: false\nyamd-image-dot-prefix: true\ntitle: T\n---\n\nB\n";
        yamd_image_doc_settings_read(fm1, strlen(fm1), &ov);
    }
    YAMD_CHECK_INT(ov.rule_set, 1);
    YAMD_CHECK_INT(ov.rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_INT(ov.folder_set, 1);
    YAMD_CHECK_STR(ov.folder, "docpics");
    YAMD_CHECK_INT(ov.relative_set, 1);
    YAMD_CHECK_INT(ov.relative, 0);
    YAMD_CHECK_INT(ov.dot_prefix_set, 1);
    YAMD_CHECK_INT(ov.dot_prefix, 1);
    yamd_settings_defaults(&global);
    global.image_insert_rule = YAMD_IMAGE_COPY;
    do { char *dst_p = global.image_folder; size_t mn = strlen(global_folder); if (mn >= sizeof global.image_folder) mn = sizeof global.image_folder - 1; memcpy(dst_p, global_folder, mn); dst_p[mn] = '\0'; } while (0);
    global.image_path_relative = 1;
    global.image_path_dot_prefix = 0;
    {
        const char *fm2 =
            "---\nyamd-image-rule: keep\ntypora-copy-images-to: docpics\n"
            "yamd-image-relative-path: false\nyamd-image-dot-prefix: true\n---\n";
        yamd_image_effective_settings(&global, fm2, strlen(fm2), &loaded);
    }
    YAMD_CHECK_INT(loaded.image_insert_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(loaded.image_folder, "docpics");
    YAMD_CHECK_INT(loaded.image_path_relative, 0);
    YAMD_CHECK_INT(loaded.image_path_dot_prefix, 1);
    {
        const char *fm3 =
            "---\nyamd-image-rule: bogus\ntypora-copy-images-to: \"\"\n"
            "yamd-image-relative-path: nope\n---\n";
        yamd_image_doc_settings_read(fm3, strlen(fm3), &ov);
    }
    YAMD_CHECK_INT(ov.rule_set, 0);
    YAMD_CHECK_INT(ov.folder_set, 1);
    YAMD_CHECK_STR(ov.folder, "");
    YAMD_CHECK_INT(ov.relative_set, 0);

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    memset(&ov, 0, sizeof ov);
    ov.rule_set = 1;
    ov.rule = YAMD_IMAGE_COPY;
    ov.folder_set = 1;
    snprintf(ov.folder, sizeof ov.folder, "assets");
    ov.relative_set = 1;
    ov.relative = 1;
    ov.dot_prefix_set = 1;
    ov.dot_prefix = 0;
    YAMD_CHECK_INT(yamd_image_set_doc_settings(&doc, &ov), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc),
                   "---\nyamd-image-rule: copy\ntypora-copy-images-to: assets\n"
                   "yamd-image-relative-path: true\nyamd-image-dot-prefix: false\n---\n");
    YAMD_CHECK_INT(yamd_image_set_doc_settings(&doc, &ov), 0);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "");
    YAMD_CHECK(yamd_doc_set_text(&doc, "x\n", 2));
    memset(&ov, 0, sizeof ov);
    ov.folder_set = 1;
    ov.folder[0] = '\0';
    YAMD_CHECK_INT(yamd_image_set_doc_settings(&doc, &ov), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "---\ntypora-copy-images-to: \"\"\n---\n\nx\n");
    yamd_image_doc_settings_read(yamd_doc_text(&doc), doc.len, &ov);
    YAMD_CHECK_INT(ov.folder_set, 1);
    YAMD_CHECK_STR(ov.folder, "");
    memset(&ov, 0, sizeof ov);
    YAMD_CHECK_INT(yamd_image_set_doc_settings(&doc, &ov), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "x\n");
    yamd_doc_free(&doc);

    /* ---- app: Preferences scope + insertion with effective settings ---- */
    png = imgm6_png(&filtered, &png_len);
    YAMD_CHECK(png != NULL);
    if (!png) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    YAMD_CHECK(yamd_image_write_file(src_a, png, png_len, NULL, 0));
    YAMD_CHECK(yamd_image_write_file(src_b, png, png_len, NULL, 0));
    ui = yamd_ui_create(900, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(png);
        free(filtered);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    yamd_settings_defaults(&app.settings);
    app.settings.remote_images = 0;
    app.settings.image_insert_rule = YAMD_IMAGE_KEEP;
    do { char *dst_p = app.settings.image_folder; size_t mn = strlen(global_folder); if (mn >= sizeof app.settings.image_folder) mn = sizeof app.settings.image_folder - 1; memcpy(dst_p, global_folder, mn); dst_p[mn] = '\0'; } while (0);
    app.settings.image_path_relative = 1;
    app.settings.image_path_dot_prefix = 0;
    YAMD_CHECK_INT(yamd_settings_save(&app.settings, cfg), 1);
    YAMD_CHECK(yamd_doc_set_path(&app.doc, doc_path));
    YAMD_CHECK(yamd_doc_set_text(&app.doc, initial, strlen(initial)));
    app.doc.caret = app.doc.anchor = app.doc.len;
    imgm6_frame_n(&app, ui, 2);

    /* No overrides: opens on Global defaults, Clear button hidden. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_page, YAMD_PREF_PAGE_GENERAL);
    imgm6_pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    YAMD_CHECK_INT(app.shell.preferences_scope, 0);
    YAMD_CHECK_INT(app.shell.preferences_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(app.shell.preferences_folder, global_folder);
    YAMD_CHECK(imgm6_pref_rect(ui, "scope").w > 0.0f);
    YAMD_CHECK_FALSE(imgm6_pref_rect(ui, "Clear document overrides").w > 0.0f);

    /* Switch to This document: copies global as a starting point, disables
     * global-only controls (clicking Remote images does nothing). */
    imgm6_pref_click(&app, ui, "scope");
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_scope, 1);
    YAMD_CHECK_INT(app.shell.preferences_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(app.shell.preferences_folder, global_folder);
    YAMD_CHECK_INT(app.shell.preferences_relative, 1);
    YAMD_CHECK_INT(app.shell.preferences_dot_prefix, 0);
    YAMD_CHECK(imgm6_pref_rect(ui, "Clear document overrides").w > 0.0f);
    imgm6_pref_click_xor(&app, ui, "Remote images", 0x5D17C002u);
    YAMD_CHECK_INT(app.shell.preferences_remote_images, 0);
    imgm6_pref_click(&app, ui, "upload-tool");
    imgm6_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.preferences_upload_preset, YAMD_UPLOAD_PRESET_CUSTOM);

    /* Edit rule copy, document folder, ./ prefix; Save writes front matter
     * and leaves global settings/config untouched. */
    imgm6_pref_click(&app, ui, "insert-rule");
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_rule, YAMD_IMAGE_COPY);
    imgm6_pref_replace(&app, ui, "image-folder", folder);
    imgm6_pref_click_xor(&app, ui, "./ prefix", 0xC0EC0001u);
    YAMD_CHECK_INT(app.shell.preferences_dot_prefix, 1);
    imgm6_pref_click(&app, ui, "Save");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.message, "Document image settings saved");
    snprintf(want, sizeof want,
             "---\ntitle: Keep me\nyamd-image-rule: copy\ntypora-copy-images-to: %s\n"
             "yamd-image-relative-path: true\nyamd-image-dot-prefix: true\n---\n\nBody\n",
             folder);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);
    YAMD_CHECK_INT(app.settings.image_insert_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(app.settings.image_folder, global_folder);
    YAMD_CHECK_INT(app.settings.image_path_dot_prefix, 0);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.image_insert_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(loaded.image_folder, global_folder);

    /* One undo restores the old document; redo brings the overrides back. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), initial);
    YAMD_CHECK_INT(yamd_doc_redo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);

    /* Insert with document overrides: rule COPY + doc folder + ./ prefix win
     * over global KEEP/global folder. */
    app.doc.caret = app.doc.anchor = app.doc.len;
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, src_a), 1);
    YAMD_CHECK(imgm6_file_exists(docpic_a));
    YAMD_CHECK_FALSE(imgm6_file_exists(gpic_a));
    text = yamd_doc_text(&app.doc);
    YAMD_CHECK(strstr(text, "./docpics/a.png") != NULL);

    /* Reopening on a document with overrides starts on This document; each
     * scope keeps its own fields when switching. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    YAMD_CHECK_INT(app.shell.preferences_scope, 1);
    YAMD_CHECK_INT(app.shell.preferences_rule, YAMD_IMAGE_COPY);
    YAMD_CHECK_STR(app.shell.preferences_folder, folder);
    YAMD_CHECK_INT(app.shell.preferences_relative, 1);
    YAMD_CHECK_INT(app.shell.preferences_dot_prefix, 1);
    imgm6_pref_click(&app, ui, "scope");
    imgm6_key(&app, ui, CUI_KEY_UP);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_scope, 0);
    YAMD_CHECK_INT(app.shell.preferences_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(app.shell.preferences_folder, global_folder);
    YAMD_CHECK_INT(app.shell.preferences_dot_prefix, 0);
    imgm6_pref_click(&app, ui, "scope");
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.preferences_scope, 1);
    YAMD_CHECK_INT(app.shell.preferences_rule, YAMD_IMAGE_COPY);
    YAMD_CHECK_STR(app.shell.preferences_folder, folder);

    /* Clear overrides: keys disappear, title and body stay, one undo brings
     * them back. */
    imgm6_pref_click(&app, ui, "Clear document overrides");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.message, "Document image overrides cleared");
    text = yamd_doc_text(&app.doc);
    YAMD_CHECK(strstr(text, "yamd-image-rule") == NULL);
    YAMD_CHECK(strstr(text, "typora-copy-images-to") == NULL);
    YAMD_CHECK(strstr(text, "yamd-image-relative-path") == NULL);
    YAMD_CHECK(strstr(text, "yamd-image-dot-prefix") == NULL);
    YAMD_CHECK(strstr(text, "title: Keep me") != NULL);
    YAMD_CHECK(strstr(text, "Body") != NULL);
    YAMD_CHECK(strstr(text, "./docpics/a.png") != NULL);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "yamd-image-rule: copy") != NULL);
    YAMD_CHECK_INT(yamd_doc_redo(&app.doc), 1);
    snprintf(clear_want, sizeof clear_want, "---\ntitle: Keep me\n---\n\nBody\n");
    YAMD_CHECK(strncmp(yamd_doc_text(&app.doc), clear_want, strlen(clear_want)) == 0);

    /* Without overrides insertion follows global KEEP: source stays put and
     * the link points at it, no copy is made. */
    app.doc.caret = app.doc.anchor = app.doc.len;
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, src_b), 1);
    YAMD_CHECK_FALSE(imgm6_file_exists(gpic_b));
    YAMD_CHECK_FALSE(imgm6_file_exists(docpic_b));
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "src/b.png") != NULL);

    /* Read-only document: This document scope disables Save and edits. */
    app.doc.readonly_user = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    imgm6_frame_n(&app, ui, 2);
    imgm6_pref_page(&app, ui, YAMD_PREF_PAGE_IMAGE);
    imgm6_pref_click(&app, ui, "scope");
    imgm6_key(&app, ui, CUI_KEY_DOWN);
    imgm6_key(&app, ui, CUI_KEY_ENTER);
    imgm6_frame_n(&app, ui, 2);
    text = yamd_doc_text(&app.doc);
    imgm6_pref_click(&app, ui, "Save");
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.preferences_open);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), text);
    imgm6_pref_click(&app, ui, "Close");
    imgm6_frame_n(&app, ui, 1);
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(png);
    free(filtered);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-117: inserting a picture into an untitled document (FR-IMG-001/002).
 * The copy goes to assets/ relative to the working directory, which is also
 * the base unresolved relative links use. The Markdown destination must be
 * assets/<name>, not ../assets/<name>; the latter came from treating "." as a
 * directory component and left the inserted picture unreadable. */
static void case_img_untitled_insert(void) {
    char dir[1024], oldcwd[1024], source[1200], target[1300], rel[256];
    unsigned char *png, *filtered = NULL;
    size_t png_len = 0;
    double iw = 0.0, ih = 0.0;
    yamd_app app;
    yamd_image_cache *cache;

    YAMD_CHECK_INT(yamd_image_path_relative(".", "assets/pic.png", rel, sizeof rel), 1);
    YAMD_CHECK_STR(rel, "assets/pic.png");
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    png = imgm6_png(&filtered, &png_len);
    YAMD_CHECK(png != NULL);
    if (!png) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    if (!imgm6_getcwd(oldcwd, sizeof oldcwd) || imgm6_chdir(dir) != 0) {
        YAMD_CHECK(0);
        free(png);
        free(filtered);
        yamd_test_temp_cleanup(dir);
        return;
    }
    snprintf(source, sizeof source, "%s/source.png", dir);
    YAMD_CHECK(yamd_image_write_file(source, png, png_len, NULL, 0));
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    yamd_settings_defaults(&app.settings);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "A ", 2), 1);
    app.doc.caret = app.doc.anchor = 2;
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, source), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "A ![source](assets/source.png)");
    YAMD_CHECK_INT((int)app.doc.caret, (int)strlen("A ![source](assets/source.png)"));
    snprintf(target, sizeof target, "%s/assets/source.png", dir);
    YAMD_CHECK(imgm6_file_exists(target));
    cache = yamd_image_cache_new();
    YAMD_CHECK(cache != NULL);
    if (cache) {
        /* No base directory mirrors an untitled view: links resolve against
         * the process working directory where the copy was written. */
        YAMD_CHECK_INT(yamd_image_cache_set_base_dir(cache, NULL), 0);
        YAMD_CHECK_INT(yamd_image_cache_size(cache, "assets/source.png",
                                             strlen("assets/source.png"), &iw, &ih),
                       1);
        YAMD_CHECK_NEAR(iw, 120.0, 0.01);
        YAMD_CHECK_NEAR(ih, 80.0, 0.01);
        yamd_image_cache_free(cache);
    }
    {
        yamd_ui *ui = yamd_ui_create(900, 650, 1.0f);
        YAMD_CHECK(ui != NULL);
        if (ui) {
            yamd_doc_view view;
            const yamd_box *img;
            yamd_doc_view_init(&view);
            YAMD_CHECK_INT(yamd_doc_view_set_source(&view, yamd_doc_text(&app.doc),
                                                    app.doc.len),
                           0);
            YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 900.0f, 650.0f), 0);
            img = imgm6_view_any_image(&view);
            YAMD_CHECK(img != NULL);
            if (img) YAMD_CHECK_NEAR(img->h, 80.0, 0.01);
            yamd_doc_view_free(&view);
            yamd_ui_destroy(ui);
        }
    }
    /* With a configured settings path the copy is anchored beside the config
     * file instead of the process working directory, so it still works when
     * the app is launched from a read-only folder. */
    snprintf(app.settings_path, sizeof app.settings_path, "%.900s/config/config.jsonc", dir);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "B ", 2), 1);
    app.doc.caret = app.doc.anchor = 2;
    YAMD_CHECK_INT(yamd_app_insert_image_file(&app, source), 1);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "![source](") != NULL);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "config/assets/source.png") != NULL);
    snprintf(target, sizeof target, "%s/config/assets/source.png", dir);
    YAMD_CHECK(imgm6_file_exists(target));
    yamd_app_free(&app);
    YAMD_CHECK_INT(imgm6_chdir(oldcwd), 0);
    free(png);
    free(filtered);
    yamd_test_temp_cleanup(dir);
}

static const yamd_test_case k_cases[] = {
    { "TC-IMG-101", "插入图片：剪贴板字节复制到配置目录、相对路径与 ./ 前缀、空格转义、重名、保留原路径、Ctrl+Shift+I 与拖放", 5,
      case_img_insert },
    { "TC-IMG-102", "缩放图片：点击选中、拖角把 Markdown 图片改成 <img> 宽高、已有标签只改宽高、布局更新、撤销、只读拒绝", 3,
      case_img_scale },
    { "TC-IMG-103", "引用更新：重命名图片后 Markdown 与 <img src> 引用改为新相对路径、保持 ./ 风格、撤销", 5,
      case_img_rename_refs },
    { "TC-IMG-104", "上传图片：首次显示完整命令行确认并保存、替身命令输出替换本地路径、取消与失败不改源码", 5,
      case_img_upload },
    { "TC-IMG-105", "损坏图片：占位框显示路径或 alt、缓存记录失败、绘制不崩溃", 3,
      case_img_broken },
    { "TC-IMG-106", "图片根路径：typora-root-url 解析/设置/清除、渲染与编辑重解析、插入相对根路径", 4,
      case_img_root_url },
    { "TC-IMG-107", "图片操作面板：字段初始化与控件、插入开选择器、规则保存、设置根路径、复制全部、浏览与只读", 4,
      case_img_ops_panel },
    { "TC-IMG-108", "全部移动复制：去重、重名避让、缺失与远端跳过、单步撤销、根路径相对目标与 ./ 前缀", 4,
      case_img_relocate_all },
    { "TC-IMG-109", "后台上传：状态栏进度与取消项、真实取消丢弃结果、上传规则先本地后替换、首次确认", 4,
      case_img_upload_background },
    { "TC-IMG-110", "上传预设与测试上传：工具默认命令、配置持久化、测试图上传确认与结果地址、改命令重确认、失败与取消", 3,
      case_img_upload_presets },
    { "TC-IMG-111", "上传命令协议与进程控制：%s 占位与追加路径、超时终止、取消终止", 3,
      case_img_upload_process },
    { "TC-IMG-112", "iPic 桥：URL 编码、localhost 回调地址提取、缺 url/超时/取消、预设选择与端到端上传", 4,
      case_img_ipic_bridge },
    { "TC-IMG-113", "全部移动复制下载网络图片：去重、按字节扩展名、重名后缀、失败与关闭开关、移动下载与单步撤销", 4,
      case_img_download_remote },
    { "TC-IMG-114", "置入废纸篓与撤销更新所有打开文档的图片引用：相对/./风格、<img src>、多标签与单步撤销", 4,
      case_img_trash_refs },
    { "TC-IMG-115", "偏好设置图片页：预填、远程图片开关、插入规则/目录/相对路径/./前缀、上传预设与命令、Close/Esc 丢弃、Save 持久化、只读可用与 Ctrl+,", 4,
      case_img_preferences_page },
    { "TC-IMG-116", "文档级图片覆盖：Front Matter 解析/生效/写入/清除、Preferences 全局/本文档范围与字段切换、插入走覆盖规则与路径、保留其他键、撤销与只读", 4,
      case_img_doc_overrides },
    { "TC-IMG-117", "未命名文档插入图片：默认 assets 目录与相对路径生成 assets/<name>、文件存在且缓存可解析、不再多出 ../", 2,
      case_img_untitled_insert }
};

const yamd_test_suite yamd_suite_imgm6 = { "imgm6", k_cases,
                                           (int)(sizeof k_cases / sizeof k_cases[0]) };
