"""Mutations for local image loading and the remote image cache
(TC-IMG-005, TC-VIEW-004).

Run from anywhere:  python tools/mutate/mutate34.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

IMAGE = "src/service/image.c"
VIEW = "src/shell/doc_view.c"
APP = "src/shell/app.c"
FILES = [IMAGE, VIEW, APP]

MUTATIONS = [
    (
        "nobasedir",
        IMAGE,
        "        } else if (cache->base_dir && cache->base_dir[0]) {",
        "        } else if (cache->base_dir && cache->base_dir[0] && cache->base_dir[1] == 0) {",
        "TC-IMG-005",
        "relative local paths ignore the document directory",
    ),
    (
        "nosheildspng",
        IMAGE,
        '    if (host_len == 14 && image_ci_prefix(host, host_len, "img.shields.io")) {',
        '    if (host_len == 15 && image_ci_prefix(host, host_len, "img.shields.io")) {',
        "TC-IMG-005",
        "shields.io badge URLs are fetched as SVG instead of the PNG variant",
    ),
    (
        "nogithubrewrite",
        IMAGE,
        "        if (image_github_badge(host_end, out, cap)) return 1;",
        "        if (image_github_badge(host_end, out, 0)) return 1;",
        "TC-IMG-005",
        "a GitHub Actions badge is not mapped to shields' PNG status badge",
    ),
    (
        "noremoteGate",
        IMAGE,
        "        if (!cache->allow_remote) goto fail;",
        "        if (cache->allow_remote < 0) goto fail;",
        "TC-IMG-005",
        "remote URLs are fetched even when remote access is off",
    ),
    (
        "nocachewrite",
        IMAGE,
        "            image_write_file(path, data, dlen);",
        "            (void)path;",
        "TC-VIEW-004",
        "a downloaded remote image is never written to the local cache",
    ),
    (
        "alwaysfetch",
        IMAGE,
        "        e->bytes = image_read_file(path, &e->bytes_len, IMAGE_MAX_FETCH);",
        "        e->bytes = NULL;",
        "TC-IMG-005",
        "a cached remote image is fetched again instead of read from disk",
    ),
    (
        "swapsize",
        IMAGE,
        "    if (width) *width = e->width;\n    if (height) *height = e->height;",
        "    if (width) *width = e->height;\n    if (height) *height = e->width;",
        "TC-IMG-005",
        "the header's width and height are reported swapped",
    ),
    (
        "nopixels",
        IMAGE,
        "    if (!e->pixels) e->pixels = image_decode_pixels(e->bytes, e->bytes_len);",
        "    if (!e->pixels) e->pixels = NULL;",
        "TC-IMG-005",
        "the image cache never decodes pixels",
    ),
    (
        "nosizecb",
        VIEW,
        "    options.image_size = yamd_image_cache_size;",
        "    options.image_size = NULL;",
        "TC-VIEW-004",
        "the view's layout is not given the image size callback",
    ),
    (
        "nopixelcb",
        VIEW,
        "    ropts.image_pixels = yamd_image_cache_pixels;",
        "    ropts.image_pixels = NULL;",
        "TC-VIEW-004",
        "the view's renderer is not given the image pixels callback",
    ),
    (
        "nodocdir",
        VIEW,
        "        dir[slash - dir] = '\\0';\n"
        "    }\n"
        "    if (yamd_image_cache_set_base_dir(view->images, dir) && view->lazy) {",
        "        dir[slash - dir] = '\\0';\n"
        "    }\n"
        "    if (yamd_image_cache_set_base_dir(NULL, dir) && view->lazy) {",
        "TC-VIEW-004",
        "syncing a document does not hand its directory to the image cache",
    ),
    (
        "noappremote",
        APP,
        "    /* Defaults until yamd_app_start loads config.jsonc (see there). */\n"
        "    yamd_doc_view_set_remote_images(&app->shell.view, app->settings.remote_images);",
        "    /* Defaults until yamd_app_start loads config.jsonc (see there). */\n"
        "    yamd_doc_view_set_remote_images(&app->shell.view, 0);",
        "TC-VIEW-004",
        "the application leaves remote image caching disabled",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
