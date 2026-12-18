"""Mutations for round 123: built-in Symbol font fallback for missing math and
Greek glyphs in PDF (TC-IO-004), and sequence activation bars across diag
layout, image renderer, PDF and HTML SVG (TC-LAY-005, TC-IO-007/021/022)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

PDF = "src/service/pdf.c"
DIAG = "src/core/diag.c"
REN = "src/core/render.c"
SVG = "src/core/visual_svg.c"
FILES = [PDF, DIAG, REN, SVG]
CL = "TC-LAY-005"
C4 = "TC-IO-004"
C7 = "TC-IO-007"
C21 = "TC-IO-021"
C22 = "TC-IO-022"

MUTATIONS = [
    # ---- PDF Symbol font fallback ----
    ('pdf_symbol_flag', PDF,
     '    ctx->font_list[ctx->font_count].symbol = 1;',
     '    ctx->font_list[ctx->font_count].symbol = 0;',
     C4, 'the fallback font is written as Helvetica instead of Symbol'),
    ('pdf_symbol_object', PDF,
     '                             f->symbol ? "<< /Type /Font /Subtype /Type1 /BaseFont /Symbol >>"\n                                       : "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica "\n                                         "/Encoding /WinAnsiEncoding >>"))',
     '                             f->symbol ? "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"\n                                       : "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica "\n                                         "/Encoding /WinAnsiEncoding >>"))',
     C4, 'Symbol font object names Helvetica'),
    ('pdf_symbol_alpha', PDF,
     '        {0x03B1, 0x61}, {0x03B2, 0x62},',
     '        {0x03B1, 0x62}, {0x03B2, 0x62},',
     C4, 'alpha maps to the beta symbol code'),
    ('pdf_symbol_arrow', PDF,
     '        {0x2260, 0xB9}, {0x2248, 0xBB}, {0x221E, 0xA5}, {0x2192, 0xAE}, {0x2190, 0xAC},',
     '        {0x2260, 0xB9}, {0x2248, 0xBB}, {0x221E, 0xA5}, {0x2192, 0xAF}, {0x2190, 0xAC},',
     C4, 'right arrow maps to the down arrow code'),
    ('pdf_symbol_le', PDF,
     '        {0x00B1, 0xB1}, {0x00D7, 0xB4}, {0x00F7, 0xB8}, {0x2264, 0xA3}, {0x2265, 0xB3},',
     '        {0x00B1, 0xB1}, {0x00D7, 0xB4}, {0x00F7, 0xB8}, {0x2264, 0xA4}, {0x2265, 0xB3},',
     C4, 'less-or-equal maps to the wrong symbol code'),
    ('pdf_symbol_unknown', PDF,
     '            *out = k_map[i].code;\n            return 1;\n        }\n    }\n    return 0;\n}',
     '            *out = k_map[i].code;\n            return 1;\n        }\n    }\n    *out = 0;\n    return 1;\n}',
     C4, 'unknown characters are treated as Symbol glyphs'),
    ('pdf_symbol_select', PDF,
     '            unsigned char symbol_byte = 0;\n            if (pdf_symbol_code(cp, &symbol_byte))\n                font_idx = pdf_font_get_symbol(ctx);',
     '            unsigned char symbol_byte = 0;\n            if (pdf_symbol_code(cp, &symbol_byte) && symbol_byte == 0xFF)\n                font_idx = pdf_font_get_symbol(ctx);',
     C4, 'Symbol font is never selected for missing glyphs'),
    ('pdf_symbol_byte', PDF,
     '            unsigned char symbol_byte = 0;\n            unsigned char byte;\n            if (pdf_symbol_code(cp, &symbol_byte))\n                byte = symbol_byte;',
     '            unsigned char symbol_byte = 0;\n            unsigned char byte;\n            if (pdf_symbol_code(cp, &symbol_byte) && symbol_byte == 0xFF)\n                byte = symbol_byte;',
     C4, 'symbol code bytes are not written'),
    ('pdf_helv_guard', PDF,
     '        if (ctx->font_list[i].face == face && !ctx->font_list[i].symbol) return i;',
     '        if (ctx->font_list[i].face == face) return i;',
     C4, 'Helvetica lookup reuses the Symbol font entry'),

    # ---- diag.c: activation parsing and layout ----
    ('diag_act_parse', DIAG,
     '        int activate = ci_prefix(s + pos, len - pos, "activate ");',
     '        int activate = 0;',
     CL, 'activate lines are treated as deactivate'),
    ('diag_act_start', DIAG,
     '            if (diag->active_start[actor] < 0) diag->active_start[actor] = diag->message_count;',
     '            if (diag->active_start[actor] < 0)\n                diag->active_start[actor] = diag->message_count + 1;',
     CL, 'activation starts one message too late'),
    ('diag_act_span', DIAG,
     '        if (end > start) {\n            top = 50.0 + start * 40.0 - 8.0;\n            bottom = 50.0 + (end - 1) * 40.0 + 32.0;',
     '        if (end < start) {\n            top = 50.0 + start * 40.0 - 8.0;\n            bottom = 50.0 + (end - 1) * 40.0 + 32.0;',
     CL, 'activation spans use the single-message geometry'),
    ('diag_act_x', DIAG,
     '        bar->x = (double)actor * 160.0 + 60.0 - 4.0;',
     '        bar->x = (double)actor * 160.0;',
     CL, 'activation bar is not centered on the lifeline'),

    # ---- render.c: activation bars ----
    ('ren_act_skip', REN,
     '            if (c->type != YAMD_BOX_DIAGRAM_ACTIVATION) continue;\n            x = ax + c->x;\n            y = ay + c->y;\n            ren_fill(ctx, x, y, c->w, c->h, fill);',
     '            if (c->type != YAMD_BOX_DIAGRAM_ACTIVATION || c->w > 0.0) continue;\n            x = ax + c->x;\n            y = ay + c->y;\n            ren_fill(ctx, x, y, c->w, c->h, fill);',
     C7, 'renderer skips activation bars'),
    ('ren_act_fill_skip', REN,
     '            ren_fill(ctx, x, y, c->w, c->h, fill);\n            ren_fill(ctx, x, y, c->w, 1.0, border);',
     '            if (c->w < 0.0) ren_fill(ctx, x, y, c->w, c->h, fill);\n            ren_fill(ctx, x, y, c->w, 1.0, border);',
     C7, 'activation bar fill is not painted'),
    ('ren_act_border_skip', REN,
     '            ren_fill(ctx, x, y, 1.0, c->h, border);\n            ren_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border);',
     '            if (c->w < 0.0) ren_fill(ctx, x, y, 1.0, c->h, border);\n            ren_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border);',
     C7, 'activation bar left border is not painted'),

    # ---- pdf.c: activation bars ----
    ('pdf_act_skip', PDF,
     '            if (c->type != YAMD_BOX_DIAGRAM_ACTIVATION) continue;\n            x = ax + c->x;\n            y = ay + c->y;\n            if (!pdf_add_fill(ctx, x, y, c->w, c->h, fill)) return 0;',
     '            if (c->type != YAMD_BOX_DIAGRAM_ACTIVATION || c->w > 0.0) continue;\n            x = ax + c->x;\n            y = ay + c->y;\n            if (!pdf_add_fill(ctx, x, y, c->w, c->h, fill)) return 0;',
     C21, 'PDF skips activation bars'),
    ('pdf_act_fill_skip', PDF,
     '            if (!pdf_add_fill(ctx, x, y, c->w, c->h, fill)) return 0;\n            if (!pdf_add_fill(ctx, x, y, c->w, 1.0, border)) return 0;',
     '            if (c->w < 0.0 && !pdf_add_fill(ctx, x, y, c->w, c->h, fill)) return 0;\n            if (!pdf_add_fill(ctx, x, y, c->w, 1.0, border)) return 0;',
     C21, 'PDF activation fill is not emitted'),
    ('pdf_act_border_skip', PDF,
     '            if (!pdf_add_fill(ctx, x, y, 1.0, c->h, border)) return 0;\n            if (!pdf_add_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border)) return 0;',
     '            if (c->w < 0.0 && !pdf_add_fill(ctx, x, y, 1.0, c->h, border)) return 0;\n            if (!pdf_add_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border)) return 0;',
     C21, 'PDF activation left border is not emitted'),

    # ---- visual_svg.c: activation bars ----
    ('svg_act_skip', SVG,
     '            if (c->type != YAMD_BOX_DIAGRAM_ACTIVATION) continue;\n            svg_hex(fcol, sizeof fcol, fill);',
     '            if (c->type != YAMD_BOX_DIAGRAM_ACTIVATION || c->w > 0.0) continue;\n            svg_hex(fcol, sizeof fcol, fill);',
     C22, 'SVG skips activation bars'),
    ('svg_act_fill_color', SVG,
     '            svg_hex(fcol, sizeof fcol, fill);\n            svg_hex(bcol, sizeof bcol, border);\n            svg_printf(out,\n                       "<rect x=\\"%.2f\\" y=\\"%.2f\\" width=\\"%.2f\\" height=\\"%.2f\\" fill=\\"%s\\" stroke=\\"%s\\" stroke-width=\\"1\\"/>",\n                       c->x, c->y, c->w, c->h, fcol, bcol);',
     '            svg_hex(fcol, sizeof fcol, border);\n            svg_hex(bcol, sizeof bcol, border);\n            svg_printf(out,\n                       "<rect x=\\"%.2f\\" y=\\"%.2f\\" width=\\"%.2f\\" height=\\"%.2f\\" fill=\\"%s\\" stroke=\\"%s\\" stroke-width=\\"1\\"/>",\n                       c->x, c->y, c->w, c->h, fcol, bcol);',
     C22, 'SVG activation bar uses the border colour as fill'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
