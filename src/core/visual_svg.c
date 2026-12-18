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

static void svg_text(yamd_md_buf *out, const char *text, double x, double baseline, double size,
                     int centered) {
    if (!text || !text[0]) return;
    if (centered) {
        svg_printf(out, "<text x=\"%.2f\" y=\"%.2f\" font-size=\"%.2f\" text-anchor=\"middle\" fill=\"currentColor\">",
                   x, baseline, size);
    } else {
        svg_printf(out, "<text x=\"%.2f\" y=\"%.2f\" font-size=\"%.2f\" fill=\"currentColor\">", x,
                   baseline, size);
    }
    svg_escaped(out, text);
    (void)yamd_md_buf_puts(out, "</text>");
}

static void svg_text_in_box(yamd_md_buf *out, const char *text, double x, double y, double w,
                            double h, double size) {
    double baseline = y + (h - size) / 2.0 + size * 0.8;
    svg_text(out, text, x + w / 2.0, baseline, size, 1);
}

/* ---- math ----------------------------------------------------------------- */

static void svg_math_walk(yamd_md_buf *out, const yamd_box *box, double ox, double oy) {
    const yamd_box *child;
    double ax = ox + box->x;
    double ay = oy + box->y;

    if (box->type == YAMD_BOX_TEXT) {
        double size = box->size > 0.0 ? box->size : (box->h > 0.0 ? box->h : YAMD_BOX_FONT_SIZE);
        if (box->text && box->text[0]) svg_text(out, box->text, ax, ay + box->baseline, size, 0);
        return;
    }
    if (box->type == YAMD_BOX_RULE) {
        if (box->w > 0.0 && box->h > 0.0) {
            svg_printf(out,
                       "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"currentColor\" fill-opacity=\"0.35\"/>",
                       ax, ay, box->w, box->h);
        }
        return;
    }
    for (child = box->first_child; child; child = child->next)
        svg_math_walk(out, child, ax, ay);
}

void yamd_svg_render_math(const yamd_box *root, yamd_md_buf *out) {
    if (!root || !out || !(root->w > 0.0) || !(root->h > 0.0)) return;
    svg_printf(out,
               "<svg xmlns=\"http://www.w3.org/2000/svg\" class=\"math\" width=\"%.2f\" height=\"%.2f\" viewBox=\"0 0 %.2f %.2f\" role=\"img\" style=\"max-width:100%%;height:auto\">",
               root->w, root->h, root->w, root->h);
    svg_math_walk(out, root, 0.0, 0.0);
    (void)yamd_md_buf_puts(out, "</svg>");
}

/* ---- diagrams ------------------------------------------------------------- */

static void svg_line(yamd_md_buf *out, double x0, double y0, double x1, double y1) {
    svg_printf(out,
               "<line x1=\"%.2f\" y1=\"%.2f\" x2=\"%.2f\" y2=\"%.2f\" stroke=\"currentColor\" stroke-opacity=\"0.6\" stroke-width=\"1\"/>",
               x0, y0, x1, y1);
}

static void svg_arrow(yamd_md_buf *out, double x0, double y0, double x1, double y1) {
    double dx = x1 - x0, dy = y1 - y0;
    double len = sqrt(dx * dx + dy * dy);
    double ux, uy;
    double head = 6.0;
    if (len < 1e-6) return;
    ux = dx / len;
    uy = dy / len;
    svg_line(out, x0, y0, x1, y1);
    svg_line(out, x1, y1, x1 - ux * head + uy * head * 0.6, y1 - uy * head - ux * head * 0.6);
    svg_line(out, x1, y1, x1 - ux * head - uy * head * 0.6, y1 - uy * head + ux * head * 0.6);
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

static void svg_node_box(yamd_md_buf *out, const yamd_box *c, double x, double y) {
    double size = c->size > 0.0 ? c->size : 14.0;
    svg_printf(out,
               "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" rx=\"2\" fill=\"currentColor\" fill-opacity=\"0.08\" stroke=\"currentColor\" stroke-opacity=\"0.25\" stroke-width=\"1\"/>",
               x, y, c->w, c->h);
    svg_text_in_box(out, c->text, x, y, c->w, c->h, size);
}

static void svg_diagram_walk(yamd_md_buf *out, const yamd_box *canvas) {
    const yamd_box *c;
    int sequence = 0;

    for (c = canvas->first_child; c; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_MESSAGE || c->type == YAMD_BOX_DIAGRAM_ACTOR)
            sequence = 1;
    }
    if (sequence) {
        for (c = canvas->first_child; c; c = c->next) {
            if (c->type != YAMD_BOX_DIAGRAM_ACTOR) continue;
            svg_line(out, c->x + c->w / 2.0, c->y + c->h, c->x + c->w / 2.0, canvas->h - 4.0);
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
            if (fabs(x2 - x1) > 1e-6) svg_arrow(out, x1, y, x2, y);
            mid = (x1 + x2) / 2.0;
            size = c->size > 0.0 ? c->size : 14.0;
            svg_text(out, c->text, mid, c->y + (c->h - 6.0) / 2.0 + size * 0.3, size, 1);
        }
    } else {
        for (c = canvas->first_child; c; c = c->next) {
            const yamd_box *from, *to;
            const char *fid, *tid;
            size_t flen, tlen;
            double x1, y1, x2, y2, dx, dy, len, ux, uy, r, hw, hh;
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
            svg_arrow(out, x1, y1, x2 - ux * r, y2 - uy * r);
        }
    }
    for (c = canvas->first_child; c; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_NODE || c->type == YAMD_BOX_DIAGRAM_ACTOR)
            svg_node_box(out, c, c->x, c->y);
    }
}

void yamd_svg_render_diagram(const yamd_box *canvas, yamd_md_buf *out) {
    if (!canvas || !out || !(canvas->w > 0.0) || !(canvas->h > 0.0)) return;
    svg_printf(out,
               "<svg xmlns=\"http://www.w3.org/2000/svg\" class=\"diagram\" width=\"%.2f\" height=\"%.2f\" viewBox=\"0 0 %.2f %.2f\" role=\"img\" style=\"max-width:100%%;height:auto\">",
               canvas->w, canvas->h, canvas->w, canvas->h);
    svg_diagram_walk(out, canvas);
    (void)yamd_md_buf_puts(out, "</svg>");
}
