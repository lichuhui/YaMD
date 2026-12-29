#include "core/visual_svg.h"
#include "core/diag.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void svg_printf(yamd_md_buf *out, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n > 0) (void)yamd_md_buf_append(out, tmp, (size_t)((size_t)n < sizeof tmp ? (size_t)n : sizeof tmp - 1));
}

static void svg_escaped(yamd_md_buf *out, const char *s) {
    size_t i;
    if (!s) return;
    for (i = 0; s[i]; i++) {
        switch (s[i]) {
        case '&': (void)yamd_md_buf_puts(out, "&amp;"); break;
        case '<': (void)yamd_md_buf_puts(out, "&lt;"); break;
        case '>': (void)yamd_md_buf_puts(out, "&gt;"); break;
        case '"': (void)yamd_md_buf_puts(out, "&quot;"); break;
        case '\'': (void)yamd_md_buf_puts(out, "&#39;"); break;
        default: (void)yamd_md_buf_append(out, &s[i], 1); break;
        }
    }
}

static void svg_hex(char *buf, size_t cap, yamd_rgba c) {
    (void)snprintf(buf, cap, "#%02x%02x%02x", (unsigned)c.r, (unsigned)c.g, (unsigned)c.b);
}

static void svg_text(yamd_md_buf *out, const char *text, double x, double baseline, double size,
                     int centered, yamd_rgba ink) {
    char col[8];
    if (!text || !text[0]) return;
    svg_hex(col, sizeof col, ink);
    if (centered) {
        svg_printf(out,
                   "<text x=\"%.2f\" y=\"%.2f\" font-size=\"%.2f\" text-anchor=\"middle\" fill=\"%s\">",
                   x, baseline, size, col);
    } else {
        svg_printf(out, "<text x=\"%.2f\" y=\"%.2f\" font-size=\"%.2f\" fill=\"%s\">", x,
                   baseline, size, col);
    }
    svg_escaped(out, text);
    (void)yamd_md_buf_puts(out, "</text>");
}

static void svg_text_in_box(yamd_md_buf *out, const char *text, double x, double y, double w,
                            double h, double size, yamd_rgba ink) {
    if (text && strchr(text, '\n')) {
        size_t len = strlen(text), i, start = 0;
        char *copy = (char *)malloc(len + 1u);
        int nlines = 1, li = 0;
        double lh = size * 1.4, ty0;
        if (!copy) return;
        for (i = 0; i < len; i++) if (text[i] == '\n') nlines++;
        memcpy(copy, text, len + 1);
        ty0 = y + (h - (double)nlines * lh) * 0.5 + size * 0.95;
        for (i = 0; i <= len; i++) {
            if (i == len || copy[i] == '\n') {
                copy[i] = '\0';
                svg_text(out, copy + start, x + w / 2.0, ty0 + (double)li * lh, size, 1, ink);
                li++;
                start = i + 1;
            }
        }
        free(copy);
        return;
    }
    {
        double baseline = y + (h - size) / 2.0 + size * 0.8;
        svg_text(out, text, x + w / 2.0, baseline, size, 1, ink);
    }
}

/* ---- math ----------------------------------------------------------------- */

static void svg_math_walk(yamd_md_buf *out, const yamd_box *box, double ox, double oy,
                          yamd_rgba ink, yamd_rgba rule_color) {
    const yamd_box *child;
    double ax = ox + box->x;
    double ay = oy + box->y;

    if (box->type == YAMD_BOX_TEXT) {
        double size = box->size > 0.0 ? box->size : (box->h > 0.0 ? box->h : YAMD_BOX_FONT_SIZE);
        if (box->text && box->text[0]) svg_text(out, box->text, ax, ay + box->baseline, size, 0, ink);
        return;
    }
    if (box->type == YAMD_BOX_RULE) {
        char col[8];
        if (box->w > 0.0 && box->h > 0.0) {
            svg_hex(col, sizeof col, box->role == YAMD_BOX_ROLE_NONE ? ink : rule_color);
            svg_printf(out,
                       "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\"/>",
                       ax, ay, box->w, box->h, col);
        }
        return;
    }
    if (box->type == YAMD_BOX_FRAME) {
        char col[8];
        double limit = box->w < box->h ? box->w : box->h;
        double th = box->size > 0.0 ? box->size : 1.0;
        if (th > limit) th = limit;
        svg_hex(col, sizeof col, ink);
        if (box->w > 0.0 && box->h > 0.0) {
            svg_printf(out,
                       "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\"/>",
                       ax, ay, box->w, th, col);
            svg_printf(out,
                       "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\"/>",
                       ax, ay + box->h - th, box->w, th, col);
            svg_printf(out,
                       "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\"/>",
                       ax, ay, th, box->h, col);
            svg_printf(out,
                       "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\"/>",
                       ax + box->w - th, ay, th, box->h, col);
        }
        /* Fall through so the framed formula is drawn inside its border. */
    }
    if (box->type == YAMD_BOX_LINE_SEG) {
        char col[8];
        double th = box->size > 0.0 ? box->size : 1.2;
        svg_hex(col, sizeof col, ink);
        if (box->checked) {
            svg_printf(out,
                       "<line x1=\"%.2f\" y1=\"%.2f\" x2=\"%.2f\" y2=\"%.2f\" stroke=\"%s\" stroke-width=\"%.2f\"/>",
                       ax, ay + box->h, ax + box->w, ay, col, th);
        } else {
            svg_printf(out,
                       "<line x1=\"%.2f\" y1=\"%.2f\" x2=\"%.2f\" y2=\"%.2f\" stroke=\"%s\" stroke-width=\"%.2f\"/>",
                       ax, ay, ax + box->w, ay + box->h, col, th);
        }
        return;
    }
    for (child = box->first_child; child; child = child->next)
        svg_math_walk(out, child, ax, ay, ink, rule_color);
}

void yamd_svg_render_math(const yamd_box *root, yamd_md_buf *out, const yamd_theme *theme) {
    yamd_theme fallback;
    yamd_rgba ink, rule_color;
    if (!root || !out || !(root->w > 0.0) || !(root->h > 0.0)) return;
    if (!theme) {
        yamd_theme_init(&fallback, YAMD_THEME_LIGHT);
        theme = &fallback;
    }
    ink = yamd_theme_color(theme, YAMD_THEME_TEXT);
    rule_color = yamd_theme_color(theme, YAMD_THEME_RULE);
    svg_printf(out,
               "<svg xmlns=\"http://www.w3.org/2000/svg\" class=\"math\" width=\"%.2f\" height=\"%.2f\" viewBox=\"0 0 %.2f %.2f\" role=\"img\" font-family=\"Cambria Math, STIX Two Math, Latin Modern Math, serif\" style=\"max-width:100%%;height:auto\">",
               root->w, root->h, root->w, root->h);
    svg_math_walk(out, root, 0.0, 0.0, ink, rule_color);
    (void)yamd_md_buf_puts(out, "</svg>");
}

/* ---- diagrams ------------------------------------------------------------- */

static void svg_line(yamd_md_buf *out, double x0, double y0, double x1, double y1,
                     yamd_rgba edge) {
    char col[8];
    svg_hex(col, sizeof col, edge);
    svg_printf(out,
               "<line x1=\"%.2f\" y1=\"%.2f\" x2=\"%.2f\" y2=\"%.2f\" stroke=\"%s\" stroke-width=\"1\"/>",
               x0, y0, x1, y1, col);
}

static void svg_arrow(yamd_md_buf *out, double x0, double y0, double x1, double y1,
                      yamd_rgba edge) {
    double dx = x1 - x0, dy = y1 - y0;
    double len = sqrt(dx * dx + dy * dy);
    double ux, uy;
    double head = 6.0;
    if (len < 1e-6) return;
    ux = dx / len;
    uy = dy / len;
    svg_line(out, x0, y0, x1, y1, edge);
    svg_line(out, x1, y1, x1 - ux * head + uy * head * 0.6, y1 - uy * head - ux * head * 0.6,
             edge);
    svg_line(out, x1, y1, x1 - ux * head - uy * head * 0.6, y1 - uy * head + ux * head * 0.6,
             edge);
}

static const yamd_box *svg_diagram_find(const yamd_box *canvas, yamd_box_type type,
                                        const char *id, size_t idlen) {
    const yamd_box *c;
    for (c = canvas->first_child; c; c = c->next) {
        if (c->type != type || !c->alt) continue;
        if (strlen(c->alt) == idlen && memcmp(c->alt, id, idlen) == 0) return c;
    }
    return NULL;
}

static const yamd_box *svg_diagram_endpoint(const yamd_box *canvas, const char *id,
                                            size_t idlen) {
    const yamd_box *b = svg_diagram_find(canvas, YAMD_BOX_DIAGRAM_NODE, id, idlen);
    return b ? b : svg_diagram_find(canvas, YAMD_BOX_DIAGRAM_GROUP, id, idlen);
}

static void svg_rect_edge_point(double cx, double cy, double w, double h, double ux,
                                double uy, double *ox, double *oy) {
    double hw = w * 0.5 + 2.0, hh = h * 0.5 + 2.0, t;
    if (fabs(ux) < 1e-6 && fabs(uy) < 1e-6) { *ox = cx; *oy = cy; return; }
    if (fabs(ux) > 1e-9 && fabs(uy) > 1e-9)
        t = (hw / fabs(ux)) < (hh / fabs(uy)) ? (hw / fabs(ux)) : (hh / fabs(uy));
    else if (fabs(ux) > 1e-9)
        t = hw / fabs(ux);
    else
        t = hh / fabs(uy);
    *ox = cx + ux * t;
    *oy = cy + uy * t;
}

static void svg_arrow_bars(yamd_md_buf *out, double tx, double ty, double ux, double uy,
                           yamd_rgba edge) {
    double head = 7.0;
    svg_line(out, tx, ty, tx - ux * head + uy * head * 0.6, ty - uy * head - ux * head * 0.6,
             edge);
    svg_line(out, tx, ty, tx - ux * head - uy * head * 0.6, ty - uy * head + ux * head * 0.6,
             edge);
}

static void svg_text_line_width_est(const char *text, double size, double *mw, int *nl) {
    size_t i, a = 0, len = strlen(text ? text : "");
    double best = 0.0;
    int n = 0;
    for (i = 0; i <= len; i++) {
        if (i == len || text[i] == '\n') {
            size_t k;
            double w = 0.0;
            for (k = a; k < i; k++) {
                unsigned char ch = (unsigned char)text[k];
                if ((ch & 0xC0) == 0x80) continue;
                w += ch < 0x80 ? (ch == ' ' ? 0.35 * size : 0.56 * size) : size;
            }
            if (w > best) best = w;
            n++;
            a = i + 1;
        }
    }
    *mw = best;
    *nl = n > 0 ? n : 1;
}

static double svg_overlap_area(double ax, double ay, double aw, double ah, double bx, double by,
                               double bw, double bh) {
    double ox = (ax + aw < bx + bw ? ax + aw : bx + bw) - (ax > bx ? ax : bx);
    double oy = (ay + ah < by + bh ? ay + ah : by + bh) - (ay > by ? ay : by);
    return (ox > 0.0 && oy > 0.0) ? ox * oy : 0.0;
}

static void svg_pick_label_pos(const yamd_box *canvas, double sx, double sy, double cx,
                               double cy, double ex, double ey, double lw, double lh,
                               const double *placed, int placed_count, double *out_lx,
                               double *out_ly) {
    static const double ts[6] = {0.5, 0.34, 0.66, 0.22, 0.78, 0.12};
    static const double xoff[7] = {0.0, -0.35, 0.35, -0.65, 0.65, -1.0, 1.0};
    static const double yoff[3] = {0.0, -1.0, 1.0};
    double best_score = -1.0, best_x = 0.5 * (sx + ex), best_y = 0.5 * (sy + ey);
    int ti, xi, yi;
    for (ti = 0; ti < 6; ti++) {
        for (xi = 0; xi < 7; xi++) {
            for (yi = 0; yi < (xi == 0 ? 3 : 1); yi++) {
                double t = ts[ti], u = 1.0 - t;
                double qx = u * u * sx + 2.0 * u * t * cx + t * t * ex;
                double qy = u * u * sy + 2.0 * u * t * cy + t * t * ey;
                double cand_x = qx + xoff[xi] * lw;
                double cand_y = qy + yoff[yi] * (lh + 14.0);
                if (cand_x < lw * 0.5 + 6.0) cand_x = lw * 0.5 + 6.0;
                if (cand_x > canvas->w - lw * 0.5 - 6.0) cand_x = canvas->w - lw * 0.5 - 6.0;
                double rx = cand_x - lw * 0.5, ry = cand_y - lh * 0.5;
                double score = 0.0;
                int k;
                const yamd_box *c;
                for (c = canvas->first_child; c; c = c->next) {
                    if (c->type == YAMD_BOX_DIAGRAM_NODE) {
                        score += 10.0 * svg_overlap_area(rx, ry, lw, lh, c->x, c->y, c->w, c->h);
                    } else if (c->type == YAMD_BOX_DIAGRAM_GROUP) {
                        score += 50.0 * svg_overlap_area(rx, ry, lw, lh, c->x, c->y, c->w, 34.0);
                    }
                }
                for (k = 0; k < placed_count; k++) {
                    const double *p = placed + k * 4;
                    score += 5.0 * svg_overlap_area(rx, ry, lw, lh, p[0], p[1], p[2], p[3]);
                }
                if (best_score < 0.0 || score < best_score) {
                    best_score = score;
                    best_x = cand_x;
                    best_y = cand_y;
                    if (score <= 0.0) goto found;
                }
            }
        }
    }
found:
    *out_lx = best_x;
    *out_ly = best_y;
}

static void svg_diagram_split(const char *text, const char **a, size_t *alen, const char **b,
                              size_t *blen) {
    const char *sep = text ? strstr(text, "->") : NULL;
    if (!sep) {
        *a = text ? text : "";
        *alen = text ? strlen(text) : 0;
        *b = *a;
        *blen = 0;
        return;
    }
    *a = text;
    *alen = (size_t)(sep - text);
    *b = sep + 2;
    *blen = strlen(sep + 2);
}

static void svg_node_box(yamd_md_buf *out, const yamd_box *c, double x, double y,
                         yamd_rgba fill, yamd_rgba border, yamd_rgba ink) {
    double size = c->size > 0.0 ? c->size : 14.0;
    int shape = c->type == YAMD_BOX_DIAGRAM_NODE ? c->shape : 0;
    char fcol[8], bcol[8];
    svg_hex(fcol, sizeof fcol, fill);
    svg_hex(bcol, sizeof bcol, border);
    if (shape == 1) {
        svg_printf(out,
                   "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" rx=\"12\" fill=\"%s\" stroke=\"%s\" stroke-width=\"1\"/>",
                   x, y, c->w, c->h, fcol, bcol);
    } else if (shape == 2) {
        svg_printf(out,
                   "<polygon points=\"%.2f,%.2f %.2f,%.2f %.2f,%.2f %.2f,%.2f\" fill=\"%s\" stroke=\"%s\" stroke-width=\"1\"/>",
                   x + c->w * 0.5, y, x + c->w, y + c->h * 0.5,
                   x + c->w * 0.5, y + c->h, x, y + c->h * 0.5, fcol, bcol);
    } else if (shape == 6) {
        double eh = c->h * 0.30;
        double rx = c->w * 0.5, ry, cy, yb;
        if (eh > 22.0) eh = 22.0;
        if (eh < 10.0) eh = 10.0;
        ry = eh * 0.5;
        cy = y + ry;
        yb = y + c->h - ry;
        svg_printf(out,
                   "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\"/>",
                   x, cy, c->w, yb - cy, fcol);
        svg_printf(out,
                   "<path d=\"M %.2f %.2f L %.2f %.2f A %.2f %.2f 0 0 0 %.2f %.2f L %.2f %.2f\" fill=\"none\" stroke=\"%s\" stroke-width=\"1\"/>",
                   x, cy, x, yb, rx, ry, x + c->w, yb, x + c->w, cy, bcol);
        svg_printf(out,
                   "<ellipse cx=\"%.2f\" cy=\"%.2f\" rx=\"%.2f\" ry=\"%.2f\" fill=\"%s\" stroke=\"%s\" stroke-width=\"1\"/>",
                   x + rx, cy, rx, ry, fcol, bcol);
    } else {
        svg_printf(out,
                   "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" rx=\"2\" fill=\"%s\" stroke=\"%s\" stroke-width=\"1\"/>",
                   x, y, c->w, c->h, fcol, bcol);
    }
    svg_text_in_box(out, c->text, x + 6.0, y, c->w - 12.0, c->h, size, ink);
}

static void svg_diagram_walk(yamd_md_buf *out, const yamd_box *canvas, yamd_rgba fill,
                             yamd_rgba border, yamd_rgba ink, yamd_rgba edge,
                             yamd_rgba page_bg, const yamd_theme *theme) {
    const yamd_box *c;
    int sequence = 0, enhanced = 0;
    yamd_diag_flow_palette pal;

    yamd_diag_flow_palette_for(theme, &pal);
    for (c = canvas->first_child; c; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_MESSAGE || c->type == YAMD_BOX_DIAGRAM_ACTOR)
            sequence = 1;
        if (c->type == YAMD_BOX_DIAGRAM_EDGE && (c->style & YAMD_DIAG_EDGE_ENHANCED))
            enhanced = 1;
    }
    if (sequence) {
        for (c = canvas->first_child; c; c = c->next) {
            if (c->type != YAMD_BOX_DIAGRAM_ACTOR) continue;
            svg_line(out, c->x + c->w / 2.0, c->y + c->h, c->x + c->w / 2.0, canvas->h - 4.0, edge);
        }
        for (c = canvas->first_child; c; c = c->next) {
            char fcol[8], bcol[8];
            if (c->type != YAMD_BOX_DIAGRAM_ACTIVATION) continue;
            svg_hex(fcol, sizeof fcol, fill);
            svg_hex(bcol, sizeof bcol, border);
            svg_printf(out,
                       "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\" stroke=\"%s\" stroke-width=\"1\"/>",
                       c->x, c->y, c->w, c->h, fcol, bcol);
        }
        for (c = canvas->first_child; c; c = c->next) {
            const yamd_box *a, *b;
            const char *aid, *bid;
            size_t alen, blen;
            double x1, x2, y, mid, size;
            if (c->type != YAMD_BOX_DIAGRAM_MESSAGE) continue;
            svg_diagram_split(c->alt ? c->alt : "", &aid, &alen, &bid, &blen);
            a = svg_diagram_find(canvas, YAMD_BOX_DIAGRAM_ACTOR, aid, alen);
            b = svg_diagram_find(canvas, YAMD_BOX_DIAGRAM_ACTOR, bid, blen);
            if (!a || !b) continue;
            x1 = a->x + a->w / 2.0;
            x2 = b->x + b->w / 2.0;
            y = c->y + c->h - 5.0;
            size = c->size > 0.0 ? c->size : 14.0;
            if (a == b) {
                double x0 = a->x + a->w;
                double loop = 24.0;
                double y2 = y + 12.0;
                svg_line(out, x0, y, x0 + loop, y, edge);
                svg_line(out, x0 + loop, y, x0 + loop, y2, edge);
                svg_arrow(out, x0 + loop, y2, x0, y2, edge);
                svg_text_in_box(out, c->text, c->x, c->y, c->w, c->h - 6.0, size, ink);
                continue;
            }
            if (fabs(x2 - x1) > 1e-6) svg_arrow(out, x1, y, x2, y, edge);
            mid = (x1 + x2) / 2.0;
            svg_text(out, c->text, mid, c->y + (c->h - 6.0) / 2.0 + size * 0.3, size, 1, ink);
        }
    } else {
        for (c = canvas->first_child; c; c = c->next) {
            double x, y;
            if (c->type != YAMD_BOX_DIAGRAM_GROUP) continue;
            x = c->x;
            y = c->y;
            {
                char fcol[8], bcol[8];
                yamd_rgba gf = enhanced ? pal.group_fill : fill;
                yamd_rgba gb = enhanced ? pal.group_stroke : border;
                svg_hex(fcol, sizeof fcol, gf);
                svg_hex(bcol, sizeof bcol, gb);
                svg_printf(out,
                           "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" rx=\"4\" fill=\"%s\" stroke=\"%s\" stroke-width=\"1\"/>",
                           x, y, c->w, c->h, fcol, bcol);
            }
        }
        for (c = canvas->first_child; c; c = c->next) {
            const yamd_box *from, *to;
            const char *fid, *tid;
            size_t flen, tlen;
            double x1, y1, x2, y2, dx, dy, len, ux, uy;
            double sx, sy, ex, ey, cx, cy;
            int curved, dashed, bidir;
            if (c->type != YAMD_BOX_DIAGRAM_EDGE) continue;
            if (enhanced && c->route && c->route_count >= 2) {
                char col[8];
                int ri;
                svg_hex(col, sizeof col, pal.edge);
                dashed = (c->style & YAMD_DIAG_EDGE_DASHED) != 0u;
                bidir = (c->style & YAMD_DIAG_EDGE_BIDIR) != 0u;
                (void)yamd_md_buf_puts(out, "<path d=\"");
                for (ri = 0; ri < c->route_count; ri++) {
                    svg_printf(out, "%s %.2f %.2f", ri == 0 ? "M" : "L",
                               c->route[ri * 2], c->route[ri * 2 + 1]);
                }
                svg_printf(out, "\" fill=\"none\" stroke=\"%s\" stroke-width=\"1.3\" stroke-linejoin=\"round\" stroke-linecap=\"round\"%s/>",
                           col, dashed ? " stroke-dasharray=\"9 6\"" : "");
                /* Filled arrowhead at end of route */
                {
                    double xt = c->route[(c->route_count - 1) * 2], yt = c->route[(c->route_count - 1) * 2 + 1];
                    int k = c->route_count - 2;
                    double bdx0, bdy0, bdl0;
                    while (k > 0 && sqrt((xt - c->route[k * 2]) * (xt - c->route[k * 2]) +
                                         (yt - c->route[k * 2 + 1]) * (yt - c->route[k * 2 + 1])) < 7.0)
                        k--;
                    bdx0 = xt - c->route[k * 2]; bdy0 = yt - c->route[k * 2 + 1];
                    bdl0 = sqrt(bdx0 * bdx0 + bdy0 * bdy0);
                    if (bdl0 > 1e-6) {
                        double aux0 = bdx0 / bdl0, auy0 = bdy0 / bdl0;
                        double abx = xt - aux0 * 9.5, aby = yt - auy0 * 9.5;
                        svg_printf(out, "<polygon points=\"%.2f,%.2f %.2f,%.2f %.2f,%.2f\" fill=\"%s\"/>",
                                   xt, yt, abx - auy0 * 3.5, aby + aux0 * 3.5, abx + auy0 * 3.5, aby - aux0 * 3.5, col);
                    }
                    if (bidir) {
                        double x0 = c->route[0], y0 = c->route[1];
                        k = 1;
                        while (k < c->route_count - 1 &&
                               sqrt((x0 - c->route[k * 2]) * (x0 - c->route[k * 2]) +
                                    (y0 - c->route[k * 2 + 1]) * (y0 - c->route[k * 2 + 1])) < 7.0)
                            k++;
                        dx = x0 - c->route[k * 2]; dy = y0 - c->route[k * 2 + 1];
                        bdl0 = sqrt(bdx0 * bdx0 + bdy0 * bdy0);
                        if (bdl0 > 1e-6) {
                            double aux0 = bdx0 / bdl0, auy0 = bdy0 / bdl0;
                            double abx = x0 - aux0 * 9.5, aby = y0 - auy0 * 9.5;
                            svg_printf(out, "<polygon points=\"%.2f,%.2f %.2f,%.2f %.2f,%.2f\" fill=\"%s\"/>",
                                       x0, y0, abx - auy0 * 3.5, aby + aux0 * 3.5, abx + auy0 * 3.5, aby - aux0 * 3.5, col);
                        }
                    }
                }
                continue;
            }
            svg_diagram_split(c->alt ? c->alt : c->text ? c->text : "", &fid, &flen, &tid,
                              &tlen);
            from = svg_diagram_endpoint(canvas, fid, flen);
            to = svg_diagram_endpoint(canvas, tid, tlen);
            if (!from || !to || from == to) continue;
            x1 = from->x + from->w / 2.0;
            y1 = from->y + from->h / 2.0;
            x2 = to->x + to->w / 2.0;
            y2 = to->y + to->h / 2.0;
            dx = x2 - x1;
            dy = y2 - y1;
            len = sqrt(dx * dx + dy * dy);
            if (len < 1e-6) continue;
            ux = dx / len;
            uy = dy / len;
            svg_rect_edge_point(x1, y1, from->w, from->h, ux, uy, &sx, &sy);
            svg_rect_edge_point(x2, y2, to->w, to->h, -ux, -uy, &ex, &ey);
            dashed = (c->style & YAMD_DIAG_EDGE_DASHED) != 0u;
            bidir = (c->style & YAMD_DIAG_EDGE_BIDIR) != 0u;
            curved = (fabs(dy) >= fabs(dx)) ? (dy > 110.0 || dy <= 0.0)
                                            : (fabs(dx) > 200.0 || dx <= 0.0);
            if (curved) {
                char col[8];
                double tx, ty, tl;
                cx = (sx + ex) / 2.0;
                cy = (sy + ey) / 2.0;
                if (fabs(dy) >= fabs(dx)) {
                    double ady = dy < 0.0 ? -dy : dy;
                    if (ady > 900.0) ady = 900.0;
                    cx -= dy <= 0.0 ? 0.36 * ady : -48.0;
                } else {
                    cy += dx <= 0.0 ? -56.0 : 48.0;
                }
                svg_hex(col, sizeof col, edge);
                svg_printf(out,
                           "<path d=\"M %.2f %.2f Q %.2f %.2f %.2f %.2f\" fill=\"none\" stroke=\"%s\" stroke-width=\"1\"%s/>",
                           sx, sy, cx, cy, ex, ey, col,
                           dashed ? " stroke-dasharray=\"6 4\"" : "");
                tx = ex - cx;
                ty = ey - cy;
                tl = sqrt(tx * tx + ty * ty);
                if (tl > 1e-6) {
                    tx /= tl;
                    ty /= tl;
                    svg_arrow_bars(out, ex, ey, tx, ty, edge);
                    if (bidir) {
                        double bdx = cx - sx, bdy = cy - sy;
                        double bl = sqrt(bdx * bdx + bdy * bdy);
                        if (bl > 1e-6)
                            svg_arrow_bars(out, sx, sy, bdx / bl, bdy / bl, edge);
                    }
                }
            } else {
                char col[8];
                svg_hex(col, sizeof col, edge);
                svg_printf(out,
                           "<line x1=\"%.2f\" y1=\"%.2f\" x2=\"%.2f\" y2=\"%.2f\" stroke=\"%s\" stroke-width=\"1\"%s/>",
                           sx, sy, ex, ey, col,
                           dashed ? " stroke-dasharray=\"6 4\"" : "");
                svg_arrow_bars(out, ex, ey, ux, uy, edge);
                if (bidir) svg_arrow_bars(out, sx, sy, -ux, -uy, edge);
            }
        }
    }
    for (c = canvas->first_child; c; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_NODE || c->type == YAMD_BOX_DIAGRAM_ACTOR)
            svg_node_box(out, c, c->x, c->y,
                         enhanced && c->type == YAMD_BOX_DIAGRAM_NODE ? pal.node_fill : fill,
                         enhanced && c->type == YAMD_BOX_DIAGRAM_NODE ? pal.node_stroke : border, ink);
    }
    if (!sequence) {
        char pcol[8], fcol[8];
        int edge_cap = 0, placed_count = 0;
        double *placed;
        svg_hex(pcol, sizeof pcol, page_bg);
        svg_hex(fcol, sizeof fcol, fill);
        for (c = canvas->first_child; c; c = c->next)
            if (c->type == YAMD_BOX_DIAGRAM_EDGE) edge_cap++;
        placed = (double *)calloc((size_t)(edge_cap > 0 ? edge_cap : 1) * 4u, sizeof(double));
        for (c = canvas->first_child; c; c = c->next) {
            if (c->type == YAMD_BOX_DIAGRAM_GROUP && c->text && c->text[0]) {
                {
                    char gfcol[8];
                    svg_hex(gfcol, sizeof gfcol, enhanced ? pal.group_fill : fill);
                    (void)fcol;
                    svg_printf(out,
                               "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"26\" rx=\"3\" fill=\"%s\"/>",
                               c->x + 16.0, c->y + 5.0, c->w - 32.0, gfcol);
                }
                svg_text(out, c->text, c->x + c->w * 0.5, c->y + 23.0, 13.0, 1, ink);
            } else if (c->type == YAMD_BOX_DIAGRAM_EDGE && c->text && c->text[0]) {
                const yamd_box *from, *to;
                const char *fid, *tid;
                size_t flen, tlen;
                double x1, y1, x2, y2, dx, dy, len, ux, uy;
                double sx, sy, ex, ey, cx, cy, lx, ly, lsize, mlw, lw, lh;
                int nl = 1, curved;
                svg_diagram_split(c->alt ? c->alt : c->text, &fid, &flen, &tid, &tlen);
                from = svg_diagram_endpoint(canvas, fid, flen);
                to = svg_diagram_endpoint(canvas, tid, tlen);
                if (!from || !to || from == to) continue;
                x1 = from->x + from->w / 2.0;
                y1 = from->y + from->h / 2.0;
                x2 = to->x + to->w / 2.0;
                y2 = to->y + to->h / 2.0;
                dx = x2 - x1;
                dy = y2 - y1;
                len = sqrt(dx * dx + dy * dy);
                if (len < 1e-6) continue;
                ux = dx / len;
                uy = dy / len;
                svg_rect_edge_point(x1, y1, from->w, from->h, ux, uy, &sx, &sy);
                svg_rect_edge_point(x2, y2, to->w, to->h, -ux, -uy, &ex, &ey);
                curved = (fabs(dy) >= fabs(dx)) ? (dy > 110.0 || dy <= 0.0)
                                                : (fabs(dx) > 200.0 || dx <= 0.0);
                cx = (sx + ex) * 0.5;
                cy = (sy + ey) * 0.5;
                if (curved) {
                    if (fabs(dy) >= fabs(dx)) {
                        double ady = dy < 0.0 ? -dy : dy;
                        if (ady > 900.0) ady = 900.0;
                        cx -= dy <= 0.0 ? 0.36 * ady : -48.0;
                    } else {
                        cy += dx <= 0.0 ? -56.0 : 48.0;
                    }
                }
                lsize = c->size > 0.0 ? c->size : 12.0;
                if (c->has_label_pos) {
                    char lfcol[8];
                    mlw = 0.0;
                    svg_text_line_width_est(c->text, lsize, &mlw, &nl);
                    lw = mlw + 12.0;
                    lh = (double)nl * (lsize * 1.4) + 6.0;
                    if (lw < 28.0) lw = 28.0;
                    lx = c->label_x; ly = c->label_y;
                    svg_hex(lfcol, sizeof lfcol, enhanced ? pal.label_fill : page_bg);
                    svg_printf(out,
                               "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" rx=\"2\" fill=\"%s\"/>",
                               lx - lw * 0.5, ly - lh * 0.5, lw, lh, lfcol);
                    svg_text_in_box(out, c->text, lx - lw * 0.5, ly - lh * 0.5, lw, lh, lsize, ink);
                    continue;
                }
                if (!(c->style & YAMD_DIAG_EDGE_ENHANCED)) {
                    /* Legacy flowcharts keep their historical label position. */
                    double r = 1.0e9, hw = to->w / 2.0 + 2.0, hh = to->h / 2.0 + 2.0;
                    if (fabs(ux) > 1e-9 && hw / fabs(ux) < r) r = hw / fabs(ux);
                    if (fabs(uy) > 1e-9 && hh / fabs(uy) < r) r = hh / fabs(uy);
                    if (r > len) r = 0.0;
                    ex = x2 - ux * r;
                    ey = y2 - uy * r;
                    lx = (x1 + ex) * 0.5;
                    ly = (y1 + ey) * 0.5;
                    if (curved) {
                        double lcx = (x1 + ex) * 0.5, lcy = (y1 + ey) * 0.5;
                        if (fabs(dy) >= fabs(dx)) lcx += 48.0;
                        else lcy += 48.0;
                        lx = 0.25 * x1 + 0.5 * lcx + 0.25 * ex;
                        ly = 0.25 * y1 + 0.5 * lcy + 0.25 * ey;
                    }
                    if (fabs(uy) >= fabs(ux))
                        svg_text(out, c->text, lx + 20.0, ly + lsize * 0.3, lsize, 1, ink);
                    else
                        svg_text(out, c->text, lx, ly - 8.0 + lsize * 0.3, lsize, 1, ink);
                    continue;
                }
                mlw = 0.0;
                svg_text_line_width_est(c->text, lsize, &mlw, &nl);
                lw = mlw + 12.0;
                lh = (double)nl * (lsize * 1.4) + 6.0;
                if (lw < 28.0) lw = 28.0;
                svg_pick_label_pos(canvas, sx, sy, cx, cy, ex, ey, lw, lh, placed, placed_count,
                                   &lx, &ly);
                if (placed && placed_count < edge_cap) {
                    double *r = placed + placed_count * 4;
                    r[0] = lx - lw * 0.5;
                    r[1] = ly - lh * 0.5;
                    r[2] = lw;
                    r[3] = lh;
                    placed_count++;
                }
                svg_printf(out,
                           "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" rx=\"3\" fill=\"%s\"/>",
                           lx - lw * 0.5, ly - lh * 0.5, lw, lh, pcol);
                svg_text_in_box(out, c->text, lx - lw * 0.5, ly - lh * 0.5, lw, lh, lsize, ink);
            }
        }
        free(placed);
    }
}

void yamd_svg_render_diagram(const yamd_box *canvas, yamd_md_buf *out, const yamd_theme *theme) {
    yamd_theme fallback;
    yamd_rgba fill, border, ink, edge;
    if (!canvas || !out || !(canvas->w > 0.0) || !(canvas->h > 0.0)) return;
    if (!theme) {
        yamd_theme_init(&fallback, YAMD_THEME_LIGHT);
        theme = &fallback;
    }
    fill = yamd_theme_color(theme, YAMD_THEME_INLINE_CODE_BACKGROUND);
    border = yamd_theme_color(theme, YAMD_THEME_TABLE_BORDER);
    ink = yamd_theme_color(theme, YAMD_THEME_TEXT);
    edge = yamd_theme_color(theme, YAMD_THEME_TEXT_MUTED);
    svg_printf(out,
               "<svg xmlns=\"http://www.w3.org/2000/svg\" class=\"diagram\" width=\"%.2f\" height=\"%.2f\" viewBox=\"0 0 %.2f %.2f\" role=\"img\" font-family=\"system-ui, -apple-system, Segoe UI, sans-serif\" style=\"max-width:100%%;height:auto\">",
               canvas->w, canvas->h, canvas->w, canvas->h);
    svg_diagram_walk(out, canvas, fill, border, ink, edge,
                     yamd_theme_color(theme, YAMD_THEME_BACKGROUND), theme);
    (void)yamd_md_buf_puts(out, "</svg>");
}
