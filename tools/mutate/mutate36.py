"""Mutations for WebP/AVIF (WIC) and SVG (nanosvg) decoding (TC-IMG-007).

Run from anywhere:  python tools/mutate/mutate36.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

IMAGE = "src/service/image.c"
SVG = "src/service/image_svg.c"
FILES = [IMAGE, SVG]

MUTATIONS = [
    (
        "nowebpmagic",
        IMAGE,
        '    return bytes && len >= 12 && memcmp(bytes, "RIFF", 4) == 0 && memcmp(bytes + 8, "WEBP", 4) == 0;',
        '    return bytes && len >= 12 && memcmp(bytes, "RIFF", 4) == 0 && memcmp(bytes + 8, "WEBX", 4) == 0;',
        "TC-IMG-007",
        "WebP files are not recognized by their RIFF/WEBP signature",
    ),
    (
        "noavifbrand",
        IMAGE,
        '        if (memcmp(brand, "avif", 4) == 0 || memcmp(brand, "avis", 4) == 0) return 1;',
        '        if (memcmp(brand, "avis", 4) == 0) return 1;',
        "TC-IMG-007",
        "AVIF files whose brand is `avif` are not recognized",
    ),
    (
        "nosvgdetect",
        IMAGE,
        '    if (!image_ci_eq(bytes + i + 1, "svg", 3)) return 0;',
        '    if (image_ci_eq(bytes + i + 1, "svg", 3)) return 0;',
        "TC-IMG-007",
        "SVG files are never detected as SVG",
    ),
    (
        "nosvgdecode",
        IMAGE,
        "    if (image_is_svg(bytes, len)) return yamd_svg_decode(bytes, len);",
        "    if (image_is_svg(bytes, len) && len == 0) return yamd_svg_decode(bytes, len);",
        "TC-IMG-007",
        "SVG bytes are decoded as raster formats instead of by nanosvg",
    ),
    (
        "nosvgrender",
        SVG,
        "    nsvgRasterize(rasterizer, image, 0.0f, 0.0f, 1.0f, out->pixels, w, h, w * 4);",
        "    nsvgRasterize(rasterizer, image, 0.0f, 0.0f, 0.0f, out->pixels, w, h, w * 4);",
        "TC-IMG-007",
        "SVG is rasterized at scale zero, producing no pixels",
    ),
    (
        "nosvgcheck",
        SVG,
        "    if (!(w > 0.0f) || !(h > 0.0f)) return 0;",
        "    if (w > 1.0e30f) return 0;",
        "TC-IMG-007",
        "an SVG without width/height is accepted instead of rejected",
    ),
    (
        "nowicprobe",
        IMAGE,
        "    if (image_is_webp(bytes, len) || image_is_avif(bytes, len))\n"
        "        return yamd_wic_probe(bytes, len, w, h);",
        "    if (image_is_webp(bytes, len) && image_is_avif(bytes, len))\n"
        "        return yamd_wic_probe(bytes, len, w, h);",
        "TC-IMG-007",
        "WebP/AVIF headers are not probed through WIC",
    ),
    (
        "nowicdecode",
        IMAGE,
        "    if (image_is_webp(bytes, len) || image_is_avif(bytes, len)) return yamd_wic_decode(bytes, len);",
        "    if (image_is_webp(bytes, len) && image_is_avif(bytes, len)) return yamd_wic_decode(bytes, len);",
        "TC-IMG-007",
        "WebP/AVIF pixels are not decoded through WIC",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
