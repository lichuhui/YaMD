"""Mutations for the M6 image workflows (TC-IMG-101..105): image copy/insert and
relative path escaping, <img> tag parsing/layout/rewriting, selection and corner
resize, reference rewriting on rename, upload command confirmation/replacement,
and the damaged-image placeholder."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

IMAGE_MD = "src/core/image_md.c"
MODEL = "src/core/model.c"
LAYOUT = "src/core/layout.c"
MANAGE = "src/service/image_manage.c"
IMAGE = "src/service/image.c"
SETTINGS = "src/service/settings.c"
APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
FILES = [IMAGE_MD, MODEL, LAYOUT, MANAGE, IMAGE, SETTINGS, APP, SHELL]

MUTATIONS = [
    (
        "img_scale_width_off_by_one",
        IMAGE_MD,
        "    snprintf(num, sizeof num, \" width=\\\"%d\\\" height=\\\"%d\\\" />\", width, height);\n",
        "    snprintf(num, sizeof num, \" width=\\\"%d\\\" height=\\\"%d\\\" />\", width - 1, height);\n",
        "TC-IMG-102",
        "rewriting an <img> tag loses one point of width",
    ),
    (
        "img_build_alt_dropped",
        IMAGE_MD,
        "    if (alt && alt_len && !img_put_escaped(&b, alt, alt_len)) goto fail;\n",
        "    (void)alt;\n    (void)alt_len;\n",
        "TC-IMG-102",
        "converting a Markdown image to <img> drops its alt text",
    ),
    (
        "img_block_range_rejects_tags",
        IMAGE_MD,
        "    if (b - a < 4 || src[a] != '<') return 0;\n",
        "    if (b - a < 4 || src[a] == '<') return 0;\n",
        "TC-IMG-102",
        "a standalone <img> HTML block is no longer recognized",
    ),
    (
        "model_html_block_not_widget",
        MODEL,
        "        if (src && yamd_img_tag_block_range(src, node->start, node->end, &ts, &te)) {\n",
        "        if (src && yamd_img_tag_block_range(src, node->start, node->end, &ts, &te) && ts > node->end) {\n",
        "TC-IMG-102",
        "an <img> HTML block is emitted as plain text instead of a picture atom",
    ),
    (
        "layout_html_block_skipped",
        LAYOUT,
        "        if (!lit || !yamd_img_tag_block_range(lit, 0, lit_len, &ts, &te)) return 1;\n",
        "        if (!lit || !yamd_img_tag_block_range(lit, 0, lit_len, &ts, &te) || te > 0) return 1;\n",
        "TC-IMG-102",
        "a standalone <img> block is not laid out",
    ),
    (
        "layout_html_width_ignored",
        LAYOUT,
        "        if (it.has_width && it.has_height) {\n            w = (double)it.width;\n            h = (double)it.height;\n        } else if (it.has_width) {\n",
        "        if (it.has_width && it.has_height) {\n            w = 10.0;\n            h = (double)it.height;\n        } else if (it.has_width) {\n",
        "TC-IMG-102",
        "the <img> tag's explicit width is ignored by layout",
    ),
    (
        "layout_broken_markdown_no_path_label",
        LAYOUT,
        "            label = node->url;\n            label_len = len;\n",
        "            label = \"\";\n            label_len = 0;\n",
        "TC-IMG-105",
        "a broken Markdown image with no alt has no path placeholder label",
    ),
    (
        "layout_broken_html_no_path_label",
        LAYOUT,
        "    } else {\n        altp = url;\n        alt_len = url_len;\n    }\n",
        "    } else {\n        altp = \"\";\n        alt_len = 0;\n    }\n",
        "TC-IMG-105",
        "a broken <img> with an empty alt has no path placeholder label",
    ),
    (
        "image_cache_percent_not_decoded",
        IMAGE,
        "            if (e->src[i] == '%' && i + 2 < e->src_len &&\n",
        "            if (e->src[i] == 0 && i + 2 < e->src_len &&\n",
        "TC-IMG-101",
        "percent-escaped local image paths are not decoded before reading",
    ),
    (
        "url_escape_space_kept",
        MANAGE,
        "        int enc = c == ' ' || c == '(' || c == ')' || c == '%' || c == '#' || c == '?' ||\n",
        "        int enc = c == '(' || c == ')' || c == '%' || c == '#' || c == '?' ||\n",
        "TC-IMG-101",
        "a space in an inserted image path is not percent-escaped",
    ),
    (
        "copy_collision_overwrites",
        MANAGE,
        "        while (im_path_exists(candidate) &&\n               !(source_path && yamd_image_path_equal(candidate, source_path))) {\n",
        "        while (im_path_exists(candidate) && candidate[0] == 0) {\n",
        "TC-IMG-101",
        "pasting the same image name twice overwrites instead of finding a free name",
    ),
    (
        "dot_prefix_not_applied",
        MANAGE,
        "            if (dot && rel[0] != '/' && strncmp(rel, \"../\", 3) != 0 && strcmp(rel, \".\") != 0 &&\n",
        "            if (dot && rel[0] == '/' && strncmp(rel, \"../\", 3) != 0 && strcmp(rel, \".\") != 0 &&\n",
        "TC-IMG-101",
        "the ./ prefix setting is ignored when writing relative image paths",
    ),
    (
        "keep_rule_copies_file",
        MANAGE,
        "    if (source_path && (rule == YAMD_IMAGE_KEEP || rule == YAMD_IMAGE_UPLOAD)) {\n",
        "    if (source_path && rule == YAMD_IMAGE_UPLOAD) {\n",
        "TC-IMG-101",
        "the KEEP insert rule copies the picture instead of linking it in place",
    ),
    (
        "alt_keeps_extension",
        MANAGE,
        "        blen = (size_t)(dot - base_start);\n",
        "        blen = strlen(base_start);\n",
        "TC-IMG-101",
        "the derived alt text keeps the file extension",
    ),
    (
        "html_block_refs_not_collected",
        MANAGE,
        "    } else if (node->type == YAMD_MD_HTML_INLINE || node->type == YAMD_MD_HTML_BLOCK) {\n",
        "    } else if (node->type == YAMD_MD_HTML_INLINE) {\n",
        "TC-IMG-103",
        "raw <img> block references are ignored when collecting upload/rename refs",
    ),
    (
        "paste_image_hook_ignored",
        APP,
        "    if (app->clipboard_image) {\n",
        "    if (app->clipboard_image && !app->doc.path) {\n",
        "TC-IMG-101",
        "pasting ignores an image on the clipboard",
    ),
    (
        "insert_caret_not_moved",
        APP,
        "    app->doc.caret = app->doc.anchor = start + n;\n",
        "    app->doc.caret = app->doc.anchor = start;\n",
        "TC-IMG-101",
        "inserting an image leaves the caret before the new source",
    ),
    (
        "upload_confirm_bypassed",
        APP,
        "    if (!app->settings.image_upload_confirmed) {\n        app->upload_pending_kind = 1;\n",
        "    if (!app->settings.image_upload_confirmed && app->settings.image_upload_command[0] == 0) {\n        app->upload_pending_kind = 1;\n",
        "TC-IMG-104",
        "the first upload runs without showing the command-line confirmation",
    ),
    (
        "upload_confirm_not_persisted",
        APP,
        "    app->settings.image_upload_confirmed = 1;\n    if (app->settings_path[0])",
        "    app->settings.image_upload_confirmed = 0;\n    if (app->settings_path[0])",
        "TC-IMG-104",
        "confirming the upload command does not stay remembered",
    ),
    (
        "upload_output_not_trimmed",
        APP,
        "    if (p != s) memmove(s, p, strlen(p) + 1);\n",
        "    if (p != s) (void)p;\n",
        "TC-IMG-104",
        "the upload output's leading whitespace is not trimmed",
    ),
    (
        "rename_refs_not_updated",
        APP,
        "            (void)yamd_app_update_image_refs(app, path, out);\n",
        "            (void)0;\n",
        "TC-IMG-103",
        "renaming an image file leaves document references unchanged",
    ),
    (
        "rename_dot_style_lost",
        APP,
        "        style.image_path_dot_prefix = ref->dot_prefix;\n",
        "        style.image_path_dot_prefix = 0;\n",
        "TC-IMG-103",
        "rewriting a ./ relative reference drops its ./ prefix",
    ),
    (
        "resize_not_applied",
        APP,
        "        if (!yamd_doc_readonly(&app->doc) &&\n            yamd_image_resize_in_doc(&app->doc, start, end, w, h)) {\n",
        "        if (!yamd_doc_readonly(&app->doc) && w < 0 &&\n            yamd_image_resize_in_doc(&app->doc, start, end, w, h)) {\n",
        "TC-IMG-102",
        "the pending corner-resize edit is never applied",
    ),
    (
        "image_command_no_picker",
        APP,
        "    app->shell.image_picker_open = true;\n    return 1;\n}",
        "    app->shell.image_picker_open = false;\n    return 1;\n}",
        "TC-IMG-101",
        "the Image command does not open its file picker",
    ),
    (
        "drop_image_ignored",
        SHELL,
        "            if (dp && yamd_image_path_is_image(dp)) {\n",
        "            if (dp && !dp[0] && yamd_image_path_is_image(dp)) {\n",
        "TC-IMG-101",
        "a dropped image file is ignored",
    ),
    (
        "corner_press_not_detected",
        SHELL,
        "                if (fabs(lx - hx) <= tol && fabs(ly - hy) <= tol) {\n",
        "                if (lx - hx > tol && fabs(ly - hy) <= tol) {\n",
        "TC-IMG-102",
        "pressing a picture's corner does not start a resize drag",
    ),
    (
        "resize_delta_sign_reversed",
        SHELL,
        "                    double dx = (lx - shell->image_resize_x0) * sx;\n",
        "                    double dx = (lx - shell->image_resize_x0) * -sx;\n",
        "TC-IMG-102",
        "dragging a corner outward shrinks the picture instead",
    ),
    (
        "resize_pending_never_set",
        SHELL,
        "                            if (nw != sw || nh != sh) {\n",
        "                            if (nw != sw && nh != sh && nw < 0) {\n",
        "TC-IMG-102",
        "a corner drag never hands the new size to the app",
    ),
    (
        "settings_dot_prefix_load_lost",
        SETTINGS,
        "            parsed.image_path_dot_prefix = value;\n",
        "            parsed.image_path_dot_prefix = 0;\n",
        "TC-IMG-101",
        "image_dot_prefix in config.jsonc is ignored on load",
    ),
    (
        "settings_rule_saved_as_copy",
        SETTINGS,
        "                       ? \"\\\"keep\\\",\\n\"\n",
        "                       ? \"\\\"copy\\\",\\n\"\n",
        "TC-IMG-101",
        "saving settings writes KEEP as copy",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
