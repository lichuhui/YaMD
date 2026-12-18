"""Mutations for the two follow-up fixes: scaling a visual block that is taller
than the PDF content height (TC-LAY-005, TC-IO-021), and rendering formulas and
diagrams as inline SVG in HTML export (TC-IO-022)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

LAY = "src/core/layout.c"
PDF = "src/service/pdf.c"
SVG = "src/core/visual_svg.c"
MDH = "src/core/md_html.c"
FILES = [LAY, PDF, SVG, MDH]
CL = "TC-LAY-005"
C21 = "TC-IO-021"
C22 = "TC-IO-022"

MUTATIONS = [
    # ---- layout: max_visual_height ----
    ('lay_max_default', LAY,
     '    options->max_visual_height = 0.0;',
     '    options->max_visual_height = 1.0;',
     CL, 'default max_visual_height is not unlimited'),
    ('lay_max_condition', LAY,
     '    if (ctx->options->max_visual_height > 0.0 && root->h > ctx->options->max_visual_height) {',
     '    if (ctx->options->max_visual_height > 0.0 && root->h > ctx->options->max_visual_height * 100.0) {',
     CL, 'tall visual blocks are not shrunk to the height limit'),
    ('lay_max_fit', LAY,
     '        double fit = ctx->options->max_visual_height / root->h;',
     '        double fit = ctx->options->max_visual_height / (root->h * 2.0);',
     CL, 'height fit factor is half of what it should be'),
    ('lay_max_apply', LAY,
     '    if (ctx->options->max_visual_height > 0.0 && root->h > ctx->options->max_visual_height) {\n        double fit = ctx->options->max_visual_height / root->h;\n        if (fit < scale) scale = fit;\n    }',
     '    if (ctx->options->max_visual_height > 0.0 && root->h > ctx->options->max_visual_height) {\n        double fit = ctx->options->max_visual_height / root->h;\n        if (fit > scale) scale = fit;\n    }',
     CL, 'height fit factor is ignored'),
    ('pdf_max_height', PDF,
     '    lo.max_visual_height = ctx.content_h;',
     '    lo.max_visual_height = 0.0;',
     C21, 'PDF does not bound visual block height'),

    # ---- visual_svg.c: escaping and text ----
    ('svg_escape_amp', SVG,
     "        case '&': (void)yamd_md_buf_puts(out, \"&amp;\"); break;",
     "        case '&': (void)yamd_md_buf_puts(out, \"&\"); break;",
     C22, 'ampersand is not XML-escaped'),
    ('svg_text_anchor', SVG,
     '        svg_printf(out, "<text x=\\"%.2f\\" y=\\"%.2f\\" font-size=\\"%.2f\\" text-anchor=\\"middle\\" fill=\\"currentColor\\">",',
     '        svg_printf(out, "<text x=\\"%.2f\\" y=\\"%.2f\\" font-size=\\"%.2f\\" text-anchor=\\"start\\" fill=\\"currentColor\\">",',
     C22, 'centered labels are left-anchored'),
    ('svg_text_escape', SVG,
     '    svg_escaped(out, text);',
     '    (void)yamd_md_buf_puts(out, text);',
     C22, 'label text is not XML-escaped'),
    ('svg_math_text_skip', SVG,
     '        if (box->text && box->text[0]) svg_text(out, box->text, ax, ay + box->baseline, size, 0);',
     '        if (box->text && box->text[0] && box->w < 0.0)\n            svg_text(out, box->text, ax, ay + box->baseline, size, 0);',
     C22, 'formula text is not drawn'),
    ('svg_math_rule_skip', SVG,
     '        if (box->w > 0.0 && box->h > 0.0) {',
     '        if (box->w > 0.0 && box->h > 0.0 && box->w < 0.0) {',
     C22, 'fraction bars are not drawn'),
    ('svg_math_class', SVG,
     '               "<svg xmlns=\\"http://www.w3.org/2000/svg\\" class=\\"math\\" width=\\"%.2f\\" height=\\"%.2f\\" viewBox=\\"0 0 %.2f %.2f\\" role=\\"img\\" style=\\"max-width:100%%;height:auto\\">",',
     '               "<svg xmlns=\\"http://www.w3.org/2000/svg\\" class=\\"mathx\\" width=\\"%.2f\\" height=\\"%.2f\\" viewBox=\\"0 0 %.2f %.2f\\" role=\\"img\\" style=\\"max-width:100%%;height:auto\\">",',
     C22, 'formula SVG has the wrong class'),
    ('svg_diagram_class', SVG,
     '               "<svg xmlns=\\"http://www.w3.org/2000/svg\\" class=\\"diagram\\" width=\\"%.2f\\" height=\\"%.2f\\" viewBox=\\"0 0 %.2f %.2f\\" role=\\"img\\" style=\\"max-width:100%%;height:auto\\">",',
     '               "<svg xmlns=\\"http://www.w3.org/2000/svg\\" class=\\"diagramx\\" width=\\"%.2f\\" height=\\"%.2f\\" viewBox=\\"0 0 %.2f %.2f\\" role=\\"img\\" style=\\"max-width:100%%;height:auto\\">",',
     C22, 'diagram SVG has the wrong class'),

    # ---- visual_svg.c: strokes and arrows ----
    ('svg_line_opacity', SVG,
     '               "<line x1=\\"%.2f\\" y1=\\"%.2f\\" x2=\\"%.2f\\" y2=\\"%.2f\\" stroke=\\"currentColor\\" stroke-opacity=\\"0.6\\" stroke-width=\\"1\\"/>",',
     '               "<line x1=\\"%.2f\\" y1=\\"%.2f\\" x2=\\"%.2f\\" y2=\\"%.2f\\" stroke=\\"currentColor\\" stroke-opacity=\\"0.7\\" stroke-width=\\"1\\"/>",',
     C22, 'diagram strokes use the wrong opacity'),
    ('svg_arrow_main_skip', SVG,
     '    svg_line(out, x0, y0, x1, y1);',
     '    if (x0 < -1e9) svg_line(out, x0, y0, x1, y1);',
     C22, 'arrow shafts are not drawn'),
    ('svg_arrow_head1_skip', SVG,
     '    svg_line(out, x1, y1, x1 - ux * head + uy * head * 0.6, y1 - uy * head - ux * head * 0.6);',
     '    if (x0 < -1e9) svg_line(out, x1, y1, x1 - ux * head + uy * head * 0.6, y1 - uy * head - ux * head * 0.6);',
     C22, 'first arrowhead barb is not drawn'),
    ('svg_arrow_head2_skip', SVG,
     '    svg_line(out, x1, y1, x1 - ux * head - uy * head * 0.6, y1 - uy * head + ux * head * 0.6);',
     '    if (x0 < -1e9) svg_line(out, x1, y1, x1 - ux * head - uy * head * 0.6, y1 - uy * head + ux * head * 0.6);',
     C22, 'second arrowhead barb is not drawn'),

    # ---- visual_svg.c: diagram structure ----
    ('svg_node_fill_opacity', SVG,
     '               "<rect x=\\"%.2f\\" y=\\"%.2f\\" width=\\"%.2f\\" height=\\"%.2f\\" rx=\\"2\\" fill=\\"currentColor\\" fill-opacity=\\"0.08\\" stroke=\\"currentColor\\" stroke-opacity=\\"0.25\\" stroke-width=\\"1\\"/>",',
     '               "<rect x=\\"%.2f\\" y=\\"%.2f\\" width=\\"%.2f\\" height=\\"%.2f\\" rx=\\"2\\" fill=\\"currentColor\\" fill-opacity=\\"0.09\\" stroke=\\"currentColor\\" stroke-opacity=\\"0.25\\" stroke-width=\\"1\\"/>",',
     C22, 'node fill uses the wrong opacity'),
    ('svg_node_border_opacity', SVG,
     '               "<rect x=\\"%.2f\\" y=\\"%.2f\\" width=\\"%.2f\\" height=\\"%.2f\\" rx=\\"2\\" fill=\\"currentColor\\" fill-opacity=\\"0.08\\" stroke=\\"currentColor\\" stroke-opacity=\\"0.25\\" stroke-width=\\"1\\"/>",',
     '               "<rect x=\\"%.2f\\" y=\\"%.2f\\" width=\\"%.2f\\" height=\\"%.2f\\" rx=\\"2\\" fill=\\"currentColor\\" fill-opacity=\\"0.08\\" stroke=\\"currentColor\\" stroke-opacity=\\"0.26\\" stroke-width=\\"1\\"/>",',
     C22, 'node border uses the wrong opacity'),
    ('svg_node_text_skip', SVG,
     '    svg_text_in_box(out, c->text, x, y, c->w, c->h, size);',
     '    if (c->w < 0.0) svg_text_in_box(out, c->text, x, y, c->w, c->h, size);',
     C22, 'node and actor labels are not drawn'),
    ('svg_sequence_detect', SVG,
     '            sequence = 1;',
     '            sequence = 0;',
     C22, 'sequence diagrams are drawn as flow charts'),
    ('svg_lifeline_skip', SVG,
     '            svg_line(out, c->x + c->w / 2.0, c->y + c->h, c->x + c->w / 2.0, canvas->h - 4.0);',
     '            if (c->x < -1e9) svg_line(out, c->x + c->w / 2.0, c->y + c->h, c->x + c->w / 2.0, canvas->h - 4.0);',
     C22, 'sequence lifelines are not drawn'),
    ('svg_message_arrow_skip', SVG,
     '            if (fabs(x2 - x1) > 1e-6) svg_arrow(out, x1, y, x2, y);',
     '            if (fabs(x2 - x1) > 1e6) svg_arrow(out, x1, y, x2, y);',
     C22, 'sequence message arrows are not drawn'),
    ('svg_message_text_skip', SVG,
     '            svg_text(out, c->text, mid, c->y + (c->h - 6.0) / 2.0 + size * 0.3, size, 1);',
     '            if (mid < -1e9) svg_text(out, c->text, mid, c->y + (c->h - 6.0) / 2.0 + size * 0.3, size, 1);',
     C22, 'sequence message labels are not drawn'),
    ('svg_find_id', SVG,
     '        if (strlen(c->alt) == idlen && memcmp(c->alt, id, idlen) == 0) return c;',
     '        if (strlen(c->alt) == idlen && memcmp(c->alt, id, idlen) == 0) return NULL;',
     C22, 'diagram ids never resolve to a box'),
    ('svg_split_ids', SVG,
     '    const char *sep = text ? strstr(text, "->") : NULL;',
     '    const char *sep = text ? strstr(text, "=>") : NULL;',
     C22, 'edge and message endpoint ids are not split'),
    ('svg_flow_arrow_skip', SVG,
     '            svg_arrow(out, x1, y1, x2 - ux * r, y2 - uy * r);',
     '            if (x1 < -1e9) svg_arrow(out, x1, y1, x2 - ux * r, y2 - uy * r);',
     C22, 'flow chart edge arrows are not drawn'),
    ('svg_node_box_skip', SVG,
     '        if (c->type == YAMD_BOX_DIAGRAM_NODE || c->type == YAMD_BOX_DIAGRAM_ACTOR)\n            svg_node_box(out, c, c->x, c->y);',
     '        if (c->type == YAMD_BOX_DIAGRAM_NODE || c->type == YAMD_BOX_DIAGRAM_ACTOR) {\n            if (c->w < 0.0) svg_node_box(out, c, c->x, c->y);\n        }',
     C22, 'diagram node boxes are not drawn'),

    # ---- md_html.c: export-only hook and fallback ----
    ('mdh_math_export_only', MDH,
     '    yamd_math_error error;\n    yamd_math_node *parsed;\n    yamd_box *root;\n    if (!g_export || !node) return 0;',
     '    yamd_math_error error;\n    yamd_math_node *parsed;\n    yamd_box *root;\n    if (!node) return 0;',
     C22, 'normal HTML rendering also emits SVG formulas'),
    ('mdh_diagram_export_only', MDH,
     '    yamd_diag *diag;\n    yamd_box *root;\n    if (!g_export || !node) return 0;',
     '    yamd_diag *diag;\n    yamd_box *root;\n    if (!node) return 0;',
     C22, 'normal HTML rendering also emits SVG diagrams'),
    ('mdh_math_call_flip', MDH,
     '        if (!md_export_math_svg(node, out))',
     '        if (md_export_math_svg(node, out))',
     C22, 'formula SVG is skipped and its source is used instead'),
    ('mdh_diagram_call_flip', MDH,
     '        if (!md_export_diagram_svg(node, out))',
     '        if (md_export_diagram_svg(node, out))',
     C22, 'diagram SVG is skipped and its source is used instead'),
    ('mdh_math_parse_fail', MDH,
     '    parsed = yamd_math_parse(node->literal ? node->literal : "", node->literal_len, &error);\n    if (!parsed) return 0;',
     '    parsed = yamd_math_parse(node->literal ? node->literal : "", node->literal_len, &error);\n    if (!parsed || node->literal_len > 0) return 0;',
     C22, 'valid formulas fall back to source text'),
    ('mdh_diagram_parse_fail', MDH,
     '    diag = yamd_diag_parse(node->literal ? node->literal : "", node->literal_len, 0);\n    if (!diag) return 0;',
     '    diag = yamd_diag_parse(node->literal ? node->literal : "", node->literal_len, 0);\n    if (!diag || node->literal_len > 0) return 0;',
     C22, 'valid diagrams fall back to source text'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
