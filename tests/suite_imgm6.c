/* M6 image workflows (docs/06 §6.5.7 loops 11-15 / TC-IMG-001..005): inserting
 * a picture with the configured folder/relative path, selecting and dragging a
 * corner to resize it into an <img> tag, updating references when an image
 * file is renamed, running the upload command stand-in (with the first-run
 * command-line confirmation), and showing a placeholder for a damaged file.
 *
 * The early decoder/cache cases in suite_image.c already use the ids
 * TC-IMG-001..007, so the feature loops use TC-IMG-101..105 here. */
#include "test.h"

#include "core/display.h"
#include "core/doc.h"
#include "core/image_md.h"
#include "core/layout.h"
#include "core/md.h"
#include "png_fixture.h"
#include "service/fileops.h"
#include "service/image.h"
#include "service/image_manage.h"
#include "service/settings.h"
#include "shell/app.h"
#include "shell/doc_view.h"
#include "shell/ui_cui.h"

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

static unsigned char *imgm6_png(unsigned char **filtered_out, size_t *len_out) {
    unsigned char rows[120 * 80];
    size_t filtered_len = 0, len = 0;
    unsigned char *filtered, *png;
    memset(rows, 0x80, sizeof rows);
    filtered = png_fixture_filter(rows, 120, 80, 1, NULL, &filtered_len);
    if (!filtered) return NULL;
    png = png_fixture_build(120, 80, 8, 0, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                            PNG_FIXTURE_ZIP_STORED, &len);
    if (!png) {
        free(filtered);
        return NULL;
    }
    if (filtered_out) *filtered_out = filtered;
    else free(filtered);
    *len_out = len;
    return png;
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
    snprintf(u->command, sizeof u->command, "%s", command ? command : "");
    snprintf(u->path, sizeof u->path, "%s", path ? path : "");
    if (u->fail) {
        if (err && err_cap) snprintf(err, err_cap, "upload stub failed");
        return -1;
    }
    if (out && out_cap) snprintf(out, out_cap, "%s", u->output);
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
    snprintf(app.settings.image_folder, sizeof app.settings.image_folder, "%s", folder);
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
    snprintf(app.settings.image_folder, sizeof app.settings.image_folder, "%s", folder);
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
        cui_input_key(ctx, CUI_KEY_I, true, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
        cmd = imgm6_frame(&app, ui);
        cui_input_key(ctx, CUI_KEY_I, false, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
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
        snprintf(ex, sizeof ex, "%s/dropped.png", dir);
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
    YAMD_CHECK_INT(s.image_upload_confirmed, 1);
    snprintf(cfg, sizeof cfg, "%s/out-config.jsonc", dir);
    YAMD_CHECK_INT(yamd_settings_save(&s, cfg), 1);
    memset(&s, 0, sizeof s);
    YAMD_CHECK_INT(yamd_settings_load(&s, cfg), 1);
    YAMD_CHECK_INT(s.image_insert_rule, YAMD_IMAGE_KEEP);
    YAMD_CHECK_STR(s.image_upload_command, "up --x");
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

/* TC-IMG-104: the upload command (FR-IMG-008, loop 14). Uploading all local
 * images runs the configured command through the process seam with each
 * image's path and replaces the Markdown and <img> destinations with the
 * returned address (trimmed). The first run shows the complete command line
 * for confirmation and persists the choice; Cancel runs nothing; a failing
 * command leaves the source unchanged; a configured command runs without a
 * second prompt once confirmed. */
static void case_img_upload(void) {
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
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
    YAMD_CHECK_INT(probe.calls, 2);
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

    /* Now confirmed: the command runs directly without the modal. */
    probe.calls = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UPLOAD_IMAGES), 1);
    imgm6_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.upload_confirm_open);
    YAMD_CHECK_INT(probe.calls, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), uploaded);

    /* Cancel: nothing runs and the source stays as it was. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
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

    /* A failing command leaves the document unchanged. */
    app.settings.image_upload_confirmed = 1;
    probe.fail = 1;
    probe.calls = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UPLOAD_IMAGES), 0);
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
      case_img_broken }
};

const yamd_test_suite yamd_suite_imgm6 = { "imgm6", k_cases,
                                           (int)(sizeof k_cases / sizeof k_cases[0]) };
