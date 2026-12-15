"""Mutations for the image-codec swap (TC-IMG-004/006/007).

Run from anywhere:  python tools/mutate/mutate37.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

PNG = "src/core/png.c"
IMAGE = "src/service/image.c"
WEBP = "src/service/image_webp.c"
AVIF = "src/service/image_avif.c"
RUST = "third_party/resvg-capi/src/lib.rs"
FILES = [PNG, IMAGE, WEBP, AVIF, RUST]

MUTATIONS = [
    (
        "pngfiltermap",
        PNG,
        '    if (png_status_is(status, "png: bad filter")) return YAMD_PNG_ERR_FILTER;',
        '    if (png_status_is(status, "png: bad filter")) return YAMD_PNG_ERR_COMPRESSED;',
        "TC-IMG-004",
        "a bad PNG row filter is reported as a zlib error",
    ),
    (
        "pnglayoutoff",
        PNG,
        "    err = png_layout_check(data, len);",
        "    err = YAMD_PNG_OK;",
        "TC-IMG-004",
        "the structural walk is skipped, so a header-only PNG is reported as a chunk error",
    ),
    (
        "pngprobeoff",
        PNG,
        "    err = yamd_png_probe(data, len, NULL);",
        "    err = YAMD_PNG_OK;",
        "TC-IMG-004",
        "IHDR validation is skipped, so a bad bit depth is reported as truncated",
    ),
    (
        "nowebpprobe",
        WEBP,
        "    if (!WebPGetInfo(bytes, len, &w, &h)) return 0;",
        "    if (WebPGetInfo(bytes, len, &w, &h)) return 0;",
        "TC-IMG-007",
        "WebP headers are never probed",
    ),
    (
        "nowebpdecode",
        WEBP,
        "    if (!WebPDecodeRGBAInto(bytes, len, image->pixels, size, w * 4)) {",
        "    if (WebPDecodeRGBAInto(bytes, len, image->pixels, size, w * 4)) {",
        "TC-IMG-007",
        "a successful WebP decode is treated as failure",
    ),
    (
        "avifdepth",
        AVIF,
        "    rgb.depth = 8;",
        "    rgb.depth = 16;",
        "TC-IMG-007",
        "AVIF RGB conversion asks for 16-bit samples in an 8-bit buffer",
    ),
    (
        "nojpeg",
        IMAGE,
        "    if (image_is_jpeg(bytes, len)) return yamd_jpeg_decode(bytes, len);",
        "    if (image_is_jpeg(bytes, len) && len == 0) return yamd_jpeg_decode(bytes, len);",
        "TC-IMG-006",
        "JPEG is sent to stb_image, whose JPEG branch is not compiled",
    ),
    (
        "svgpremul",
        RUST,
        "            let c = px.demultiply();\n"
        "            let at = i * 4;\n"
        "            dst[at] = c.red();\n"
        "            dst[at + 1] = c.green();\n"
        "            dst[at + 2] = c.blue();\n"
        "            dst[at + 3] = c.alpha();",
        "            let at = i * 4;\n"
        "            dst[at] = px.red();\n"
        "            dst[at + 1] = px.green();\n"
        "            dst[at + 2] = px.blue();\n"
        "            dst[at + 3] = px.alpha();",
        "TC-IMG-007",
        "resvg output stays premultiplied, so a half-transparent red becomes 128,0,0,128",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
