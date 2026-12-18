"""Mutations for round 125: cross-page PDF curve clipping and extra Symbol
mappings (TC-IO-004/021), dynamic activation nesting and sequence autonumber
(TC-LAY-005/IO-021/022), and JPEG image export (TC-IO-007/016/018/020,
TC-PREF-001)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

PDF = "src/service/pdf.c"
DIAG = "src/core/diag.c"
IMGEXP = "src/service/image_export.c"
IMGJPEG = "src/service/image_jpeg.c"
IO = "src/service/io.c"
SETTINGS = "src/service/settings.c"
SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
FILES = [PDF, DIAG, IMGEXP, IMGJPEG, IO, SETTINGS, SHELL, APP]
CL = "TC-LAY-005"
C4 = "TC-IO-004"
C7 = "TC-IO-007"
C16 = "TC-IO-016"
C18 = "TC-IO-018"
C20 = "TC-IO-020"
C21 = "TC-IO-021"
C22 = "TC-IO-022"
P1 = "TC-PREF-001"

MUTATIONS = [
    # ---- extra Symbol mappings ----
    ('sym_ohm', PDF,
     '{0x2126, 0x57}, {0x22C5, 0xD7}, {0x27E8, 0xE1}, {0x27E9, 0xF1},',
     '{0x2126, 0x58}, {0x22C5, 0xD7}, {0x27E8, 0xE1}, {0x27E9, 0xF1},',
     C4, 'ohm sign maps to X instead of W'),
    ('sym_dot', PDF,
     '{0x22C5, 0xD7}', '{0x22C5, 0xD8}',
     C4, 'dot operator maps to logical and'),
    ('sym_angle_left', PDF,
     '{0x27E8, 0xE1}, {0x27E9, 0xF1},',
     '{0x27E8, 0xE2}, {0x27E9, 0xF1},',
     C4, 'mathematical angle bracket maps to wrong code'),
    ('sym_angle_alt', PDF,
     '{0x2329, 0xE1}, {0x232A, 0xF1},',
     '{0x2329, 0xE1}, {0x232A, 0xF2},',
     C4, 'angle bracket variant maps to wrong code'),

    # ---- PDF cross-page curve clipping ----
    ('curve_fast_cond', PDF,
     'if (miny >= start - 1e-9 && maxy < end - 1e-9)',
     'if (miny >= start - 1e-9 || maxy < end - 1e-9)',
     C21, 'curve crossing a page is emitted whole on its start page'),
    ('curve_roots_skip', PDF,
     'if (target <= miny + 1e-9 || target >= maxy - 1e-9) continue;',
     'if (target <= miny + 1e-9 || target >= maxy - 1e-9 || target > 0.0) continue;',
     C21, 'page boundary crossings are never solved'),
    ('curve_root_bisect', PDF,
     'if (fu * fv < 0.0) {',
     'if (fu * fv < 0.0 && cap < 0) {',
     C21, 'bisection root search is disabled'),
    ('curve_split_tb', PDF,
     'pdf_cubic_split(orig, tb, left, right);',
     'pdf_cubic_split(orig, (ta + tb) * 0.5, left, right);',
     C21, 'segment split uses the midpoint instead of the segment end'),
    ('curve_split_ta', PDF,
     'pdf_cubic_split(left, ta / tb, drop, sub);',
     'pdf_cubic_split(left, 0.5, drop, sub);',
     C21, 'second split uses a fixed parameter'),
    ('curve_page_mid', PDF,
     'page = pdf_page_for(ctx, mid);',
     'page = pdf_page_for(ctx, orig[0].y);',
     C21, 'all curve pieces are placed on the starting page'),
    ('curve_first_boundary_only', PDF,
     'for (k = first + 1; k <= last && k < ctx->page_count; k++) {',
     'for (k = first + 1; k <= last && k < ctx->page_count && k < first + 2; k++) {',
     C21, 'only the first page boundary is split'),
    ('curve_page_base', PDF,
     'double base = ctx->breaks[page];',
     'double base = ctx->breaks[0];',
     C21, 'curve pieces on later pages use page 0 coordinates'),

    # ---- dynamic activation nesting ----
    ('diag_level_zero', DIAG,
     'node->level = diag->active_top[actor] ? diag->active_top[actor]->level + 1 : 0;',
     'node->level = 0;',
     CL, 'nested activations lose their level offset'),
    ('diag_cap_eight', DIAG,
     'node->start = start;\n    node->level = diag->active_top[actor] ? diag->active_top[actor]->level + 1 : 0;',
     'node->start = start;\n    node->level = diag->active_top[actor] ? diag->active_top[actor]->level + 1 : 0;\n    if (node->level >= 8) { free(node); return 0; }',
     CL, 'activation nesting is still capped at eight levels'),
    ('diag_pop_none', DIAG,
     'node = diag->active_top[actor];\n    if (!node) return 0;',
     'node = diag->active_top[actor];\n    if (!node || node->level >= 0) return 0;',
     CL, 'deactivate never closes an activation'),

    # ---- sequence autonumber ----
    ('diag_autonumber_enable', DIAG,
     'diag->autonumber = 1;\n            diag->autonumber_next = 1;',
     'diag->autonumber = 0;\n            diag->autonumber_next = 1;',
     CL, 'autonumber directive does not enable numbering'),
    ('diag_autonumber_off', DIAG,
     'diag->autonumber = 0;',
     'diag->autonumber = 1;',
     CL, 'autonumber off keeps numbering enabled'),
    ('diag_autonumber_start', DIAG,
     'diag->autonumber_next = 1;',
     'diag->autonumber_next = 2;',
     CL, 'autonumber starts at 2'),
    ('diag_autonumber_inc', DIAG,
     'diag->autonumber ? diag->autonumber_next++ : 0;',
     'diag->autonumber ? diag->autonumber_next : 0;',
     CL, 'autonumber never increments'),
    ('diag_dump_number', DIAG,
     'if (diag->messages[i].number > 0)\n            buf_printf(&buf, " number=%d", diag->messages[i].number);',
     'if (diag->messages[i].number > 100)\n            buf_printf(&buf, " number=%d", diag->messages[i].number);',
     CL, 'dump omits message numbers'),
    ('diag_layout_number', DIAG,
     'if (diag->messages[i].number > 0) {',
     'if (diag->messages[i].number > 100) {',
     CL, 'layout does not prefix numbered message labels'),
    ('diag_layout_number_fmt', DIAG,
     'snprintf(numbered, sizeof numbered, "%d. %s", diag->messages[i].number,',
     'snprintf(numbered, sizeof numbered, "%d %s", diag->messages[i].number,',
     CL, 'numbered label omits the period'),

    # ---- JPEG image export ----
    ('img_init_format', IMGEXP,
     'options->format = YAMD_IMAGE_FORMAT_PNG;',
     'options->format = YAMD_IMAGE_FORMAT_JPEG;',
     C7, 'image export defaults to JPEG'),
    ('img_format_name', IMGEXP,
     'if (format == YAMD_IMAGE_FORMAT_JPEG) return "jpeg";',
     'if (format == YAMD_IMAGE_FORMAT_JPEG) return "jpg";',
     C7, 'JPEG format name is wrong'),
    ('img_format_ext', IMGEXP,
     'if (format == YAMD_IMAGE_FORMAT_JPEG) return "jpg";',
     'if (format == YAMD_IMAGE_FORMAT_JPEG) return "png";',
     C7, 'JPEG extension is png'),
    ('img_format_from_name', IMGEXP,
     'for (k = 0; k < 3; k++) {',
     'for (k = 0; k < 1; k++) {',
     C7, 'jpeg/jpg names are not recognized'),
    ('img_format_validate', IMGEXP,
     'if (opt->format != YAMD_IMAGE_FORMAT_PNG && opt->format != YAMD_IMAGE_FORMAT_JPEG) {',
     'if (opt->format < 0) {',
     C7, 'invalid image format is not rejected'),
    ('img_format_dispatch', IMGEXP,
     'if (opt->format == YAMD_IMAGE_FORMAT_JPEG) {',
     'if (opt->format == YAMD_IMAGE_FORMAT_JPEG && opt->quality < 0) {',
     C7, 'JPEG option still encodes PNG'),
    ('img_jpeg_quality', IMGEXP,
     'if (yamd_jpeg_encode(canvas.pixels, (uint32_t)width, (uint32_t)height, opt->quality,',
     'if (yamd_jpeg_encode(canvas.pixels, (uint32_t)width, (uint32_t)height, 75,',
     C7, 'JPEG quality setting is ignored'),
    ('jpeg_encode_len', IMGJPEG,
     '*out_len = (size_t)jsize;',
     '*out_len = (size_t)jsize / 2;',
     C7, 'JPEG buffer length is truncated'),
    ('io_default_format', IO,
     'options->image_format = YAMD_IMAGE_FORMAT_PNG;',
     'options->image_format = YAMD_IMAGE_FORMAT_JPEG;',
     C16, 'export option defaults to JPEG'),
    ('io_front_matter_format', IO,
     'if (f >= 0) {\n            options->image_format = f;\n            applied++;\n        }',
     'if (f >= 0) {\n            options->image_format = YAMD_IMAGE_FORMAT_PNG;\n            applied++;\n        }',
     C18, 'front matter image format is ignored'),
    ('settings_parse_format', SETTINGS,
     'if (format >= 0) parsed.export_opts.image_format = format;',
     'if (format >= 0) parsed.export_opts.image_format = YAMD_IMAGE_FORMAT_PNG;',
     P1, 'settings loader ignores export_image_format'),
    ('settings_save_format', SETTINGS,
     'ok = fprintf(f, "  \\"export_image_format\\": \\"%s\\",\\n", name) > 0;',
     'ok = fprintf(f, "  \\"export_image_format\\": \\"png\\",\\n") > 0;',
     P1, 'settings writer always stores png'),
    ('shell_dialog_format_reset', SHELL,
     'if (shell->export_work.image_format != YAMD_IMAGE_FORMAT_JPEG)\n            shell->export_work.image_format = YAMD_IMAGE_FORMAT_PNG;',
     'if (shell->export_work.image_format != YAMD_IMAGE_FORMAT_JPEG)\n            shell->export_work.image_format = YAMD_IMAGE_FORMAT_PNG;\n        else\n            shell->export_work.image_format = YAMD_IMAGE_FORMAT_PNG;',
     C20, 'dialog select cannot keep JPEG'),
    ('shell_picker_jpeg', SHELL,
     'if (shell->export_work.image_format == YAMD_IMAGE_FORMAT_JPEG) {',
     'if (shell->export_work.image_format == YAMD_IMAGE_FORMAT_JPEG && shell->export_work.image_format < 0) {',
     C20, 'JPEG save picker keeps PNG title/filter'),
    ('app_worker_format', APP,
     'io.format = job->opts.image_format;',
     'io.format = YAMD_IMAGE_FORMAT_PNG;',
     C20, 'worker ignores the chosen image format'),
    ('app_picker_ext', APP,
     'if (o->format == YAMD_EXPORT_IMAGE) return yamd_image_format_extension(o->image_format);',
     'if (o->format == YAMD_EXPORT_IMAGE) return yamd_export_format_extension(o->format);',
     C20, 'save picker/default path uses .png for JPEG'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
