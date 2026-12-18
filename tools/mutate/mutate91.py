"""Mutations for HTML export (TC-IO-001/002, FR-IO-002, NFR-SEC-004):
export-mode raw HTML escaping and URL scheme filtering, outline and heading
anchors, image data-URI rewriting (MIME sniffing, percent decoding, base64),
the document shell, and the atomic file writer."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

MDH = "src/core/md_html.c"
IO = "src/service/io.c"
FILES = [MDH, IO]
C1 = "TC-IO-001"
C2 = "TC-IO-002"

MUTATIONS = [
    # ---- md_html export mode ----
    ('ex_raw_html_escaped', MDH,
     "    if (g_export) {\n        md_buf_put_escaped_html(out, s, len);",
     "    if (g_export && len == (size_t)-1) {\n        md_buf_put_escaped_html(out, s, len);",
     C2, 'raw HTML is passed through in export mode'),
    ('ex_ieq_no_lower', MDH,
     "        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));",
     "        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 1);",
     C2, 'scheme comparison stops being case-insensitive'),
    ('ex_url_js_allowed', MDH,
     "    if (md_ascii_ieq(s + start, colon - start, \"javascript\")) return 0;",
     "    if (md_ascii_ieq(s + start, colon - start, \"jscript\")) return 0;",
     C2, 'javascript: URLs are allowed through'),
    ('ex_url_vb_allowed', MDH,
     "    if (md_ascii_ieq(s + start, colon - start, \"vbscript\")) return 0;",
     "    if (md_ascii_ieq(s + start, colon - start, \"vbs\")) return 0;",
     C2, 'vbscript: URLs are allowed through'),
    ('ex_url_data_link_allowed', MDH,
     "        if (!image) return 0;\n        p = colon + 1;",
     "        if (!image && len == 0) return 0;\n        p = colon + 1;",
     C2, 'data:image URLs are allowed on links'),
    ('ex_url_data_png_removed', MDH,
     "    static const char *const ok_types[] = {\"png\", \"jpeg\", \"jpg\", \"gif\", \"webp\", \"bmp\", \"avif\"};",
     "    static const char *const ok_types[] = {\"pngx\", \"jpeg\", \"jpg\", \"gif\", \"webp\", \"bmp\", \"avif\"};",
     C1, 'data:image/png images are neutralised'),
    ('ex_url_data_svg_allowed', MDH,
     "        for (k = 0; k < sizeof ok_types / sizeof ok_types[0]; k++) {\n"
     "            if (md_ascii_ieq(s + mstart, mlen, ok_types[k])) return 1;\n"
     "        }\n"
     "        return 0;\n"
     "    }\n"
     "    return 1;\n"
     "}",
     "        for (k = 0; k < sizeof ok_types / sizeof ok_types[0]; k++) {\n"
     "            if (md_ascii_ieq(s + mstart, mlen, ok_types[k])) return 1;\n"
     "        }\n"
     "        return 1;\n"
     "    }\n"
     "    return 1;\n"
     "}",
     C2, 'SVG and other data:image types are allowed on images'),
    ('ex_url_relative_blocked', MDH,
     "        if (c == '/' || c == '?' || c == '#') return 1;",
     "        if (c == '/' || c == '?' || c == '#') return 0;",
     C2, 'relative URLs containing a slash are neutralised'),
    ('ex_url_no_scheme_blocked', MDH,
     "    if (i >= len) return 1;\n    colon = i;",
     "    if (i >= len) return 0;\n    colon = i;",
     C2, 'a plain relative URL with no slash is neutralised'),
    ('ex_put_url_inverted', MDH,
     "    if (g_export && !md_url_safe(s, len, image)) {",
     "    if (g_export && md_url_safe(s, len, image)) {",
     C2, 'safe and unsafe URLs are swapped'),
    ('ex_image_rewrite_skipped', MDH,
     "            if (g_export && g_image_url) {",
     "            if (g_export && g_image_url && img_len == (size_t)-1) {",
     C1, 'the image URL rewrite callback is never called'),
    ('ex_image_fallback_emptied', MDH,
     "                } else {\n"
     "                    md_put_url(out, img_url, img_len, 1);\n"
     "                }",
     "                } else {\n"
     "                    md_put_url(out, \"\", 0, 1);\n"
     "                }",
     C1, 'a failed image rewrite drops the original URL'),
    ('ex_image_safe_flag', MDH,
     "                    md_put_url(out, rewritten.data ? rewritten.data : \"\", rewritten.len, 1);",
     "                    md_put_url(out, rewritten.data ? rewritten.data : \"\", rewritten.len, 0);",
     C1, 'rewritten data:image URLs are checked as links'),
    ('ex_anchor_build_export_skipped', MDH,
     "    if ((doc->options.toc || export_opts) && heading_count > 0) {",
     "    if ((doc->options.toc || (export_opts && export_opts->outline)) && heading_count > 0) {",
     C1, 'export headings lose ids when TOC is off and outline is off'),
    ('ex_outline_condition_inverted', MDH,
     "    if (export_opts && export_opts->outline && heading_count > 0) {",
     "    if (export_opts && !export_opts->outline && heading_count > 0) {",
     C1, 'the outline is emitted when disabled and omitted when enabled'),
    ('ex_outline_class_wrong', MDH,
     "        yamd_md_buf_puts(out, \"<nav class=\\\"outline\\\">\\n\");",
     "        yamd_md_buf_puts(out, \"<nav class=\\\"toc\\\">\\n\");",
     C1, 'the outline nav has the wrong class'),
    ('ex_outline_text_unescaped', MDH,
     "            md_heading_text(heading, &text);\n"
     "            md_buf_put_escaped_html(out, text.data ? text.data : \"\", text.len);",
     "            md_heading_text(heading, &text);\n"
     "            yamd_md_buf_append(out, text.data ? text.data : \"\", text.len);",
     C2, 'outline link text is not escaped'),
    ('ex_wrapper_ignores_options', MDH,
     "    md_render_html_impl(doc, out, options);\n}",
     "    md_render_html_impl(doc, out, NULL);\n}",
     C1, 'the export entry point ignores its options'),

    # ---- io.c: shell and escaping ----
    ('io_title_default', IO,
     "    title = options && options->title && options->title[0] ? options->title : \"Document\";",
     "    title = options && options->title && options->title[0] ? options->title : \"Untitled\";",
     C1, 'the default title is wrong'),
    ('io_title_unescaped', IO,
     "         io_put_escaped(&buf, title) && yamd_md_buf_puts(&buf, \"</title>\\n\");",
     "         yamd_md_buf_puts(&buf, title) && yamd_md_buf_puts(&buf, \"</title>\\n\");",
     C2, 'the title is not escaped'),
    ('io_escape_amp', IO,
     "        case '&': rep = \"&amp;\"; break;",
     "        case '&': rep = \"&\"; break;",
     C2, 'ampersands are not escaped'),
    ('io_escape_lt', IO,
     "        case '<': rep = \"&lt;\"; break;",
     "        case '<': rep = \"<\"; break;",
     C2, 'less-than signs are not escaped'),
    ('io_escape_quote', IO,
     "        case '\"': rep = \"&quot;\"; break;",
     "        case '\"': rep = \"\\\"\"; break;",
     C2, 'double quotes are not escaped'),
    ('io_escape_apos', IO,
     "        case '\\'': rep = \"&#39;\"; break;",
     "        case '\\'': rep = \"'\"; break;",
     C2, 'apostrophes are not escaped'),
    ('io_doctype_charset', IO,
     "                          \"<!DOCTYPE html>\\n<html>\\n<head>\\n<meta charset=\\\"utf-8\\\">\\n\"",
     "                          \"<!DOCTYPE html>\\n<html>\\n<head>\\n<meta charset=\\\"utf-16\\\">\\n\"",
     C1, 'the document declares the wrong charset'),
    ('io_viewport_wrong', IO,
     "                          \"<meta name=\\\"viewport\\\" content=\\\"width=device-width, initial-scale=1\\\">\\n\"",
     "                          \"<meta name=\\\"viewport\\\" content=\\\"width=600\\\">\\n\"",
     C1, 'the viewport meta is wrong'),
    ('io_style_ignores_empty', IO,
     "    if (ok && css && css[0]) {",
     "    if (ok && css) {",
     C1, 'an empty CSS string still emits a style block'),
    ('io_style_inverted', IO,
     "    if (ok && css && css[0]) {",
     "    if (ok && css && !css[0]) {",
     C1, 'non-empty CSS is not embedded'),
    ('io_head_extra_uses_body', IO,
     "    if (ok && options) ok = io_put_block(&buf, options->head_extra);",
     "    if (ok && options) ok = io_put_block(&buf, options->body_extra);",
     C1, 'head extra content is taken from body_extra'),
    ('io_body_extra_uses_head', IO,
     "    if (ok && options) ok = io_put_block(&buf, options->body_extra);",
     "    if (ok && options) ok = io_put_block(&buf, options->head_extra);",
     C1, 'body extra content is taken from head_extra'),
    ('io_put_block_newline_missing', IO,
     "    if (text[len - 1] != '\\n' && !yamd_md_buf_puts(out, \"\\n\")) return 0;",
     "    if (text[len - 1] != '\\n' && !yamd_md_buf_puts(out, \"\")) return 0;",
     C1, 'appended blocks do not end with a newline'),
    ('io_strict_ignored', IO,
     "    if (options && options->strict) mopts.strict = 1;",
     "    if (options && options->strict) mopts.strict = 0;",
     C1, 'the strict option has no effect'),
    ('io_null_markdown_empty', IO,
     "    if (!markdown && len) {",
     "    if (!markdown) {",
     C1, 'an empty NULL markdown is rejected'),
    ('io_embed_gate_ignored', IO,
     "        if (options->embed_images) {",
     "        if (options->embed_images && options->base_dir == NULL) {",
     C1, 'embed_images is ignored when a base directory is set'),
    ('io_embed_base_dir_ignored', IO,
     "            ictx.base_dir = options->base_dir;",
     "            ictx.base_dir = NULL;",
     C1, 'relative images ignore the base directory'),
    ('io_outline_not_forwarded', IO,
     "        ropts.outline = options->outline ? 1 : 0;",
     "        ropts.outline = 0;",
     C1, 'the outline option is not forwarded to the renderer'),
    ('io_options_init_outline_on', IO,
     "    memset(options, 0, sizeof *options);\n}",
     "    memset(options, 0, sizeof *options);\n    options->outline = 1;\n}",
     C1, 'options init does not leave every option zeroed'),

    # ---- io.c: base64 and MIME sniffing ----
    ('io_base64_first_char', IO,
     "        quad[0] = io_b64[(v >> 18) & 63u];\n"
     "        quad[1] = io_b64[(v >> 12) & 63u];\n"
     "        quad[2] = io_b64[(v >> 6) & 63u];\n"
     "        quad[3] = io_b64[v & 63u];",
     "        quad[0] = io_b64[(v >> 12) & 63u];\n"
     "        quad[1] = io_b64[(v >> 12) & 63u];\n"
     "        quad[2] = io_b64[(v >> 6) & 63u];\n"
     "        quad[3] = io_b64[v & 63u];",
     C1, 'the first base64 character uses the wrong bits'),
    ('io_base64_advance', IO,
     "        if (!yamd_md_buf_append(out, quad, 4)) return 0;\n        i += 3;",
     "        if (!yamd_md_buf_append(out, quad, 4)) return 0;\n        i += 2;",
     C1, 'the base64 loop advances by two bytes'),
    ('io_base64_2byte_third', IO,
     "            quad[1] = io_b64[(v >> 12) & 63u];\n"
     "            quad[2] = io_b64[(v >> 6) & 63u];\n"
     "            quad[3] = '=';",
     "            quad[1] = io_b64[(v >> 12) & 63u];\n"
     "            quad[2] = '=';\n"
     "            quad[3] = '=';",
     C1, 'a two-byte tail is padded one character too early'),
    ('io_base64_1byte_first', IO,
     "            quad[1] = io_b64[(v >> 12) & 63u];\n"
     "            quad[2] = '=';\n"
     "            quad[3] = '=';",
     "            quad[1] = '=';\n"
     "            quad[2] = '=';\n"
     "            quad[3] = '=';",
     C1, 'a one-byte tail loses its second base64 character'),
    ('io_sniff_png', IO,
     "        d[5] == 0x0A && d[6] == 0x1A && d[7] == 0x0A)",
     "        d[5] == 0x0A && d[6] == 0x1A && d[7] == 0x0B)",
     C1, 'PNG is not recognised'),
    ('io_sniff_jpeg', IO,
     "    if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return \"image/jpeg\";",
     "    if (n >= 3 && d[0] == 0xFF && d[1] == 0xD9 && d[2] == 0xFF) return \"image/jpeg\";",
     C1, 'JPEG is not recognised'),
    ('io_sniff_gif', IO,
     "    if (n >= 6 && (memcmp(d, \"GIF87a\", 6) == 0 || memcmp(d, \"GIF89a\", 6) == 0)) return \"image/gif\";",
     "    if (n >= 6 && memcmp(d, \"GIF87a\", 6) == 0) return \"image/gif\";",
     C1, 'GIF89a is not recognised'),
    ('io_sniff_webp', IO,
     "    if (n >= 12 && memcmp(d, \"RIFF\", 4) == 0 && memcmp(d + 8, \"WEBP\", 4) == 0) return \"image/webp\";",
     "    if (n >= 12 && memcmp(d, \"RIFF\", 4) == 0 && memcmp(d + 8, \"WEBQ\", 4) == 0) return \"image/webp\";",
     C1, 'WebP is not recognised'),
    ('io_sniff_bmp', IO,
     "    if (n >= 2 && d[0] == 'B' && d[1] == 'M') return \"image/bmp\";",
     "    if (n >= 2 && d[0] == 'B' && d[1] == 'N') return \"image/bmp\";",
     C1, 'BMP is not recognised'),
    ('io_sniff_avif', IO,
     "        (memcmp(d + 8, \"avif\", 4) == 0 || memcmp(d + 8, \"avis\", 4) == 0))",
     "        (memcmp(d + 8, \"avis\", 4) == 0))",
     C1, 'AVIF is not recognised'),
    ('io_sniff_unknown_as_png', IO,
     "        return \"image/avif\";\n    return NULL;\n}",
     "        return \"image/avif\";\n    return \"image/png\";\n}",
     C1, 'unknown bytes are embedded as PNG'),

    # ---- io.c: local path decoding ----
    ('io_percent_decode_disabled', IO,
     "        if (s[i] == '%' && i + 2 < len && io_hex((unsigned char)s[i + 1]) >= 0 &&\n"
     "            io_hex((unsigned char)s[i + 2]) >= 0) {",
     "        if (s[i] == '%' && i + 2 < len && io_hex((unsigned char)s[i + 1]) < 0 &&\n"
     "            io_hex((unsigned char)s[i + 2]) >= 0) {",
     C1, 'percent-encoded local names are not decoded'),
    ('io_percent_decode_nibble', IO,
     "            out[o++] = (char)((io_hex((unsigned char)s[i + 1]) << 4) |\n"
     "                              io_hex((unsigned char)s[i + 2]));",
     "            out[o++] = (char)((io_hex((unsigned char)s[i + 1]) << 2) |\n"
     "                              io_hex((unsigned char)s[i + 2]));",
     C1, 'percent decoding shifts the high nibble wrongly'),

    # ---- io.c: atomic file writer ----
    ('io_file_write_condition', IO,
     "    r = fs->write_temp(fs->user, path, html, hlen, tmp, sizeof tmp);\n"
     "    free(html);\n"
     "    if (r != YAMD_FS_OK) {",
     "    r = fs->write_temp(fs->user, path, html, hlen, tmp, sizeof tmp);\n"
     "    free(html);\n"
     "    if (r == YAMD_FS_OK) {",
     C1, 'a successful temporary write is treated as failure'),
    ('io_file_replace_condition', IO,
     "    r = fs->replace(fs->user, tmp, path);\n"
     "    if (r != YAMD_FS_OK) {",
     "    r = fs->replace(fs->user, tmp, path);\n"
     "    if (r == YAMD_FS_OK) {",
     C1, 'a successful replace is treated as failure'),
    ('io_file_no_discard', IO,
     "        if (fs->discard) fs->discard(fs->user, tmp);",
     "        if (fs->discard && path == NULL) fs->discard(fs->user, tmp);",
     C1, 'a failed replace leaves the temporary file behind'),
    ('io_file_disk_fs', IO,
     "    if (!yamd_export_html(markdown, len, options, &html, &hlen, err, err_cap)) return 0;\n"
     "    fs = yamd_fs_active();",
     "    if (!yamd_export_html(markdown, len, options, &html, &hlen, err, err_cap)) return 0;\n"
     "    fs = yamd_fs_disk();",
     C1, 'the writer ignores the installed file-system stand-in'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
