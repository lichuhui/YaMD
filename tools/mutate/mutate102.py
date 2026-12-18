"""Mutations for round 124: expanded Symbol fallback mappings (TC-IO-004),
nested activation bars (TC-LAY-005), and curved skip-layer edges across the
image renderer, PDF and HTML SVG (TC-IO-007/021/022)."""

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
    # ---- expanded Symbol mappings ----
    ('sym_theta_variant', PDF,
     '        {0x03D1, 0x4A}, {0x03C2, 0x56},',
     '        {0x03D1, 0x4B}, {0x03C2, 0x56},',
     C4, 'theta symbol maps to the wrong code'),
    ('sym_minus', PDF,
     '        {0x2212, 0x2D}, {0x2135, 0xC0},',
     '        {0x2212, 0x2B}, {0x2135, 0xC0},',
     C4, 'Unicode minus maps to plus'),
    ('sym_uparrow', PDF,
     '        {0x21D1, 0xDD}, {0x21D3, 0xDF},',
     '        {0x21D1, 0xDE}, {0x21D3, 0xDF},',
     C4, 'double up arrow maps to double right arrow'),

    # ---- nested activation bars ----
    ('diag_nested_activate', DIAG,
     '            if (depth < DIAG_ACT_DEPTH) {\n                diag->active_start[actor * DIAG_ACT_DEPTH + depth] = diag->message_count;\n                diag->active_depth[actor] = depth + 1;\n            }',
     '            if (depth == 0) {\n                diag->active_start[actor * DIAG_ACT_DEPTH + depth] = diag->message_count;\n                diag->active_depth[actor] = depth + 1;\n            }',
     CL, 'nested activate is ignored'),
    ('diag_nested_deactivate', DIAG,
     '        } else if (diag->active_depth[actor] > 0) {\n            int depth = diag->active_depth[actor] - 1;\n            diag->active_depth[actor] = depth;',
     '        } else if (diag->active_depth[actor] > 0) {\n            int depth = 0;\n            diag->active_depth[actor] = depth;',
     CL, 'deactivate closes the outer activation instead of the inner one'),
    ('diag_nested_x', DIAG,
     '        bar->x = (double)actor * 160.0 + 60.0 - 4.0 + (double)diag->activations[i].level * 8.0;',
     '        bar->x = (double)actor * 160.0 + 60.0 - 4.0;',
     CL, 'nested activation bars are not offset to the right'),

    # ---- renderer curved edges ----
    ('ren_curve_condition', REN,
     '            curved = (fabs(dy) >= fabs(dx)) ? (dy > 110.0 || dy <= 0.0)\n                                            : (fabs(dx) > 200.0 || dx <= 0.0);',
     '            curved = (fabs(dy) >= fabs(dx)) ? (dy > 1100.0 || dy <= 0.0)\n                                            : (fabs(dx) > 200.0 || dx <= 0.0);',
     C7, 'skip-layer edges stay straight in the renderer'),
    ('ren_curve_offset', REN,
     '                if (fabs(dy) >= fabs(dx))\n                    cx += 48.0;\n                else\n                    cy += 48.0;',
     '                if (fabs(dy) >= fabs(dx))\n                    cx += 0.0;\n                else\n                    cy += 0.0;',
     C7, 'curve control point sits on the straight line'),
    ('ren_curve_sample', REN,
     '                    if (si > 0) ren_line_px(ctx, prevx, prevy, px, py, edge, 1);',
     '                    if (si > 100) ren_line_px(ctx, prevx, prevy, px, py, edge, 1);',
     C7, 'renderer samples no curve segments'),
    ('ren_curve_head_skip', REN,
     '                        ren_line_px(ctx, ex, ey, ex - tx * 6.0 + ty * 3.6,\n                                    ey - ty * 6.0 - tx * 3.6, edge, 1);',
     '                        if (ex < -1e9)\n                            ren_line_px(ctx, ex, ey, ex - tx * 6.0 + ty * 3.6,\n                                        ey - ty * 6.0 - tx * 3.6, edge, 1);',
     C7, 'curved edge first arrowhead barb is not drawn'),

    # ---- PDF curved edges ----
    ('pdf_curve_condition', PDF,
     '            curved = (fabs(dy) >= fabs(dx)) ? (dy > 110.0 || dy <= 0.0)\n                                            : (fabs(dx) > 200.0 || dx <= 0.0);',
     '            curved = (fabs(dy) >= fabs(dx)) ? (dy > 1100.0 || dy <= 0.0)\n                                            : (fabs(dx) > 200.0 || dx <= 0.0);',
     C21, 'skip-layer edges stay straight in PDF'),
    ('pdf_curve_emit_skip', PDF,
     '                if (!pdf_add_curve(ctx, x1, y1, c1x, c1y, c2x, c2y, ex, ey, edge, 1.0)) return 0;',
     '                if (x1 < -1e9 && !pdf_add_curve(ctx, x1, y1, c1x, c1y, c2x, c2y, ex, ey, edge, 1.0)) return 0;',
     C21, 'PDF curve path is not emitted'),
    ('pdf_curve_head_skip', PDF,
     '                    if (!pdf_add_line(ctx, ex, ey, ex - tx * 6.0 + ty * 3.6,\n                                      ey - ty * 6.0 - tx * 3.6, edge, 1.0))\n                        return 0;',
     '                    if (ex < -1e9 && !pdf_add_line(ctx, ex, ey, ex - tx * 6.0 + ty * 3.6,\n                                      ey - ty * 6.0 - tx * 3.6, edge, 1.0))\n                        return 0;',
     C21, 'PDF curved edge first arrowhead barb is not emitted'),

    # ---- SVG curved edges ----
    ('svg_curve_condition', SVG,
     '            curved = (fabs(dy) >= fabs(dx)) ? (dy > 110.0 || dy <= 0.0)\n                                            : (fabs(dx) > 200.0 || dx <= 0.0);',
     '            curved = (fabs(dy) >= fabs(dx)) ? (dy > 1100.0 || dy <= 0.0)\n                                            : (fabs(dx) > 200.0 || dx <= 0.0);',
     C22, 'skip-layer edges stay straight in SVG'),
    ('svg_curve_emit_skip', SVG,
     '                svg_printf(out,\n                           "<path d=\\"M %.2f %.2f Q %.2f %.2f %.2f %.2f\\" fill=\\"none\\" stroke=\\"%s\\" stroke-width=\\"1\\"/>",',
     '                if (edge.a == 0)\n                    svg_printf(out,\n                               "<path d=\\"M %.2f %.2f Q %.2f %.2f %.2f %.2f\\" fill=\\"none\\" stroke=\\"%s\\" stroke-width=\\"1\\"/>",',
     C22, 'SVG curve path is not emitted'),
    ('svg_curve_head_skip', SVG,
     '                    svg_line(out, ex, ey, ex - tx * 6.0 + ty * 3.6, ey - ty * 6.0 - tx * 3.6,\n                             edge);',
     '                    if (ex < -1e9)\n                        svg_line(out, ex, ey, ex - tx * 6.0 + ty * 3.6,\n                                 ey - ty * 6.0 - tx * 3.6, edge);',
     C22, 'SVG curved edge first arrowhead barb is not drawn'),
    ('svg_curve_label_pos', SVG,
     '                lx = 0.25 * x1 + 0.5 * cx + 0.25 * ex;\n                ly = 0.25 * y1 + 0.5 * cy + 0.25 * ey;\n            } else {\n                svg_arrow(out, x1, y1, ex, ey, edge);',
     '                lx = 0.0;\n                ly = 0.0;\n            } else {\n                svg_arrow(out, x1, y1, ex, ey, edge);',
     C22, 'SVG curved edge label is not placed on the curve midpoint'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
