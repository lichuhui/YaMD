#include "core/visual_svg.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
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
    double baseline = y + (h - size) / 2.0 + size * 0.8;
    svg_text(out, text, x + w / 2.0, baseline, size, 1, ink);
}

static void svg_text_center_at(yamd_md_buf *out, const char *text, double cx, double cy,
                               double size, yamd_rgba ink) {
    svg_text(out, text, cx, cy + size * 0.3, size, 1, ink);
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
    char fcol[8], bcol[8];
    svg_hex(fcol, sizeof fcol, fill);
    svg_hex(bcol, sizeof bcol, border);
    svg_printf(out,
               "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" rx=\"2\" fill=\"%s\" stroke=\"%s\" stroke-width=\"1\"/>",
               x, y, c->w, c->h, fcol, bcol);
    svg_text_in_box(out, c->text, x, y, c->w, c->h, size, ink);
}

static void svg_diagram_walk(yamd_md_buf *out, const yamd_box *canvas, yamd_rgba fill,
                             yamd_rgba border, yamd_rgba ink, yamd_rgba edge) {
    const yamd_box *c;
    int sequence = 0;

    for (c = canvas->first_child; c; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_MESSAGE || c->type == YAMD_BOX_DIAGRAM_ACTOR)
            sequence = 1;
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
            const yamd_box *from, *to;
            const char *fid, *tid;
            size_t flen, tlen;
            double x1, y1, x2, y2, dx, dy, len, ux, uy, r, hw, hh;
            double ex, ey, cx, cy, lx, ly;
            int curved;
            if (c->type != YAMD_BOX_DIAGRAM_EDGE) continue;
            svg_diagram_split(c->alt ? c->alt : c->text ? c->text : "", &fid, &flen, &tid,
                              &tlen);
            from = svg_diagram_find(canvas, YAMD_BOX_DIAGRAM_NODE, fid, flen);
            to = svg_diagram_find(canvas, YAMD_BOX_DIAGRAM_NODE, tid, tlen);
            if (!from || !to) continue;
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
            hw = to->w / 2.0 + 2.0;
            hh = to->h / 2.0 + 2.0;
            r = 1.0e9;
            if (fabs(ux) > 1e-9) {
                double v = hw / fabs(ux);
                if (v < r) r = v;
            }
            if (fabs(uy) > 1e-9) {
                double v = hh / fabs(uy);
                if (v < r) r = v;
            }
            if (r > len) r = 0.0;
            ex = x2 - ux * r;
            ey = y2 - uy * r;
            curved = (fabs(dy) >= fabs(dx)) ? (dy > 110.0 || dy <= 0.0)
                                            : (fabs(dx) > 200.0 || dx <= 0.0);
            lx = (x1 + ex) / 2.0;
            ly = (y1 + ey) / 2.0;
            if (curved) {
                char col[8];
                double tx, ty, tl;
                cx = (x1 + ex) / 2.0;
                cy = (y1 + ey) / 2.0;
                if (fabs(dy) >= fabs(dx))
                    cx += 48.0;
                else
                    cy += 48.0;
                svg_hex(col, sizeof col, edge);
                svg_printf(out,
                           "<path d=\"M %.2f %.2f Q %.2f %.2f %.2f %.2f\" fill=\"none\" stroke=\"%s\" stroke-width=\"1\"/>",
                           x1, y1, cx, cy, ex, ey, col);
                tx = ex - cx;
                ty = ey - cy;
                tl = sqrt(tx * tx + ty * ty);
                if (tl > 1e-6) {
                    tx /= tl;
                    ty /= tl;
                    svg_line(out, ex, ey, ex - tx * 6.0 + ty * 3.6, ey - ty * 6.0 - tx * 3.6,
                             edge);
                    svg_line(out, ex, ey, ex - tx * 6.0 - ty * 3.6, ey - ty * 6.0 + tx * 3.6,
                             edge);
                }
                lx = 0.25 * x1 + 0.5 * cx + 0.25 * ex;
                ly = 0.25 * y1 + 0.5 * cy + 0.25 * ey;
            } else {
                svg_arrow(out, x1, y1, ex, ey, edge);
            }
            if (c->text && c->text[0]) {
                double lsize = c->size > 0.0 ? c->size : 12.0;
                if (fabs(uy) >= fabs(ux))
                    svg_text_center_at(out, c->text, lx + 20.0, ly, lsize, ink);
                else
                    svg_text_center_at(out, c->text, lx, ly - 8.0, lsize, ink);
            }
        }
    }
    for (c = canvas->first_child; c; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_NODE || c->type == YAMD_BOX_DIAGRAM_ACTOR)
            svg_node_box(out, c, c->x, c->y, fill, border, ink);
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
    svg_diagram_walk(out, canvas, fill, border, ink, edge);
    (void)yamd_md_buf_puts(out, "</svg>");
}
