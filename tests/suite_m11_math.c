/* FR-MATH-003 extension commands: \cancel, \bcancel, \bbox, \binom, \overline
 * and \underline across AST, box layout, SVG, screen pixels, PDF vectors and
 * allocation-failure sweeps. */

#include "test.h"

#include "core/canvas.h"
#include "core/display.h"
#include "core/inflate.h"
#include "core/math.h"
#include "core/md.h"
#include "core/render.h"
#include "core/theme.h"
#include "core/visual_svg.h"
#include "service/export_latex.h"
#include "service/io.h"
#include "service/pdf.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct box_hit {
    const yamd_box *box;
    double x;
    double y;
} box_hit;

static int count_boxes_type(const yamd_box *box, yamd_box_type type) {
    int n = 0;
    const yamd_box *child;
    if (!box) return 0;
    if (box->type == type) n++;
    for (child = box->first_child; child; child = child->next)
        n += count_boxes_type(child, type);
    return n;
}

static void collect_hits(const yamd_box *box, yamd_box_type type, double ox, double oy,
                         box_hit *hits, int cap, int *count) {
    const yamd_box *child;
    double ax, ay;
    if (!box || !count) return;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == type && hits && *count < cap) {
        hits[*count].box = box;
        hits[*count].x = ax;
        hits[*count].y = ay;
        (*count)++;
    }
    for (child = box->first_child; child; child = child->next)
        collect_hits(child, type, ax, ay, hits, cap, count);
}

static int find_text_hit_rec(const yamd_box *box, const char *text, double ox, double oy,
                             box_hit *out) {
    const yamd_box *child;
    double ax, ay;
    if (!box) return 0;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_TEXT && box->text && strcmp(box->text, text) == 0) {
        out->box = box;
        out->x = ax;
        out->y = ay;
        return 1;
    }
    for (child = box->first_child; child; child = child->next)
        if (find_text_hit_rec(child, text, ax, ay, out)) return 1;
    return 0;
}

static int find_text_hit(const yamd_box *box, const char *text, box_hit *out) {
    memset(out, 0, sizeof *out);
    return find_text_hit_rec(box, text, 0.0, 0.0, out);
}

static const yamd_box *find_stack_matrix(const yamd_box *box) {
    const yamd_box *child;
    if (!box) return NULL;
    if (box->type == YAMD_BOX_MATRIX && box->rows == 2 && box->cols == 1) return box;
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *found = find_stack_matrix(child);
        if (found) return found;
    }
    return NULL;
}

static int math_text_clean_of_char(const yamd_box *box, char ch) {
    const yamd_box *child;
    if (!box) return 1;
    if (box->type == YAMD_BOX_TEXT && box->text && strchr(box->text, ch)) return 0;
    for (child = box->first_child; child; child = child->next)
        if (!math_text_clean_of_char(child, ch)) return 0;
    return 1;
}

static int count_substr(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    const char *p = hay;
    int count = 0;
    if (!hay || !needle || n == 0) return 0;
    for (;;) {
        const char *hit = strstr(p, needle);
        if (!hit) break;
        count++;
        p = hit + n;
    }
    return count;
}

static int color_same(yamd_rgba a, yamd_rgba b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static int count_non_bg(const yamd_canvas *canvas, yamd_rgba bg) {
    int x, y, n = 0;
    for (y = 0; y < canvas->height; y++) {
        for (x = 0; x < canvas->width; x++) {
            yamd_rgba p = yamd_canvas_at(canvas, x, y);
            if (p.r != bg.r || p.g != bg.g || p.b != bg.b) n++;
        }
    }
    return n;
}

static int near_color(const yamd_canvas *canvas, double x, double y, int radius, yamd_rgba want) {
    int cx = (int)floor(x), cy = (int)floor(y), dx, dy;
    for (dy = -radius; dy <= radius; dy++) {
        for (dx = -radius; dx <= radius; dx++) {
            int px = cx + dx, py = cy + dy;
            if (px < 0 || py < 0 || px >= canvas->width || py >= canvas->height) continue;
            if (color_same(yamd_canvas_at(canvas, px, py), want)) return 1;
        }
    }
    return 0;
}

static yamd_box *render_tex_pixels(const char *tex, int draw_text, yamd_canvas *canvas,
                                   yamd_theme *theme) {
    yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
    yamd_box *root = node ? yamd_math_layout(node) : NULL;
    yamd_render_options opts;
    yamd_math_free(node);
    yamd_theme_init(theme, YAMD_THEME_LIGHT);
    if (yamd_canvas_init(canvas, 240, 200) != 0) {
        yamd_box_free(root);
        return NULL;
    }
    (void)yamd_render_fill_page(theme, canvas);
    yamd_render_options_init(&opts);
    opts.draw_text = draw_text;
    opts.width = 220.0;
    if (!root || yamd_render_block(theme, root, 20.0, 20.0, NULL, &opts, canvas) != 0) {
        yamd_box_free(root);
        yamd_canvas_free(canvas);
        return NULL;
    }
    return root;
}

static void case_m11x_parse_ast(void) {
    /* FR-MATH-003 */
    static const struct {
        const char *tex;
        yamd_math_type type;
        const char *type_name;
        const char *dump_word;
    } items[] = {
        { "\\cancel{x+1}", YAMD_MATH_CANCEL, "cancel", "cancel" },
        { "\\bcancel{x}", YAMD_MATH_BCANCEL, "bcancel", "bcancel" },
        { "\\bbox{y}", YAMD_MATH_BBOX, "bbox", "bbox" },
        { "\\bbox[red]{y+1}", YAMD_MATH_BBOX, "bbox", "bbox \"red\"" },
        { "\\binom{n}{k}", YAMD_MATH_BINOM, "binom", "binom" },
        { "\\overline{AB}", YAMD_MATH_OVERLINE, "overline", "overline" },
        { "\\underline{u}", YAMD_MATH_UNDERLINE, "underline", "underline" }
    };
    size_t i;
    YAMD_CHECK(yamd_box_type_name(YAMD_BOX_FRAME) != NULL);
    YAMD_CHECK_STR(yamd_box_type_name(YAMD_BOX_FRAME), "bbox");
    YAMD_CHECK_STR(yamd_box_type_name(YAMD_BOX_LINE_SEG), "line_seg");
    YAMD_CHECK_STR(yamd_box_type_name(YAMD_BOX_CHECKBOX), "checkbox");
    YAMD_CHECK_STR(yamd_math_type_name(YAMD_MATH_FRAC), "frac");

    for (i = 0; i < sizeof items / sizeof items[0]; i++) {
        yamd_math_error err;
        yamd_math_node *root = yamd_math_parse(items[i].tex, strlen(items[i].tex), &err);
        char *dump;
        YAMD_CHECK(root != NULL && !err.set);
        if (!root) continue;
        YAMD_CHECK_INT(root->type, YAMD_MATH_ROW);
        YAMD_CHECK(root->first_child != NULL);
        if (root->first_child) {
            YAMD_CHECK_INT(root->first_child->type, items[i].type);
            YAMD_CHECK(root->first_child->next == NULL);
            YAMD_CHECK_STR(yamd_math_type_name(root->first_child->type), items[i].type_name);
        }
        dump = yamd_math_dump(root);
        YAMD_CHECK(dump != NULL);
        if (dump) {
            YAMD_CHECK(strstr(dump, items[i].dump_word) != NULL);
            free(dump);
        }
        yamd_math_free(root);
    }

    {
        const char *tex = "\\bbox[red]{y+1}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        YAMD_CHECK(node && node->first_child && node->first_child->first_child);
        if (node && node->first_child && node->first_child->first_child) {
            const yamd_math_node *bnode = node->first_child;
            YAMD_CHECK(bnode->text != NULL && strcmp(bnode->text, "red") == 0);
            YAMD_CHECK(bnode->first_child->next == NULL);
        }
        YAMD_CHECK(box != NULL);
        if (box) {
            YAMD_CHECK(count_boxes_type(box, YAMD_BOX_FRAME) == 1);
            YAMD_CHECK(count_boxes_type(box, YAMD_BOX_TEXT) == 3);
            YAMD_CHECK(math_text_clean_of_char(box, '[') && math_text_clean_of_char(box, ']'));
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }
    {
        const char *hex_tex = "\\bbox[#ff0000]{y}";
        yamd_math_node *node = yamd_math_parse(hex_tex, strlen(hex_tex), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        YAMD_CHECK(node && node->first_child);
        if (node && node->first_child) {
            YAMD_CHECK_INT(node->first_child->type, YAMD_MATH_BBOX);
            YAMD_CHECK(node->first_child->text &&
                       strcmp(node->first_child->text, "#ff0000") == 0);
            YAMD_CHECK(node->first_child->next == NULL);
        }
        YAMD_CHECK(box && count_boxes_type(box, YAMD_BOX_TEXT) == 1 &&
                   count_boxes_type(box, YAMD_BOX_FRAME) == 1);
        yamd_box_free(box);
        yamd_math_free(node);
    }
    {
        const char *lt = "\\bbox{\\cancel{\\label{eq7}x}}";
        yamd_math_node *node = yamd_math_parse(lt, strlen(lt), NULL);
        YAMD_CHECK(node != NULL);
        YAMD_CHECK(yamd_math_label(node) != NULL);
        if (yamd_math_label(node)) YAMD_CHECK_STR(yamd_math_label(node), "eq7");
        yamd_math_free(node);
    }
    {
        const char *opts = "border:#ff0000;background:yellow;padding:0.4em";
        const char *tex = "\\bbox[border:#ff0000;background:yellow;padding:0.4em]{y}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        YAMD_CHECK(node && node->first_child);
        if (node && node->first_child) {
            YAMD_CHECK(node->first_child->text &&
                       strcmp(node->first_child->text, opts) == 0);
        }
        yamd_math_free(node);
    }
    {
        const char *tex = "\\bbox{\\cancel{x}}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        YAMD_CHECK(node && node->first_child && node->first_child->first_child);
        if (node && node->first_child && node->first_child->first_child) {
            const yamd_math_node *bbox_n = node->first_child;
            const yamd_math_node *inner_row = bbox_n->first_child;
            YAMD_CHECK_INT(bbox_n->type, YAMD_MATH_BBOX);
            YAMD_CHECK_INT(inner_row->type, YAMD_MATH_ROW);
            YAMD_CHECK_INT(inner_row->first_child->type, YAMD_MATH_CANCEL);
        }
        YAMD_CHECK(box != NULL);
        if (box) {
            box_hit frames[4], lines[4];
            int nf = 0, nl = 0;
            collect_hits(box, YAMD_BOX_FRAME, 0.0, 0.0, frames, 4, &nf);
            collect_hits(box, YAMD_BOX_LINE_SEG, 0.0, 0.0, lines, 4, &nl);
            YAMD_CHECK_INT(nf, 1);
            YAMD_CHECK_INT(nl, 1);
            YAMD_CHECK(nf == 1 && count_boxes_type(frames[0].box, YAMD_BOX_LINE_SEG) == 1);
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }
    {
        const char *tex = "\\frac{a}{b}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        char *dump = node ? yamd_math_dump(node) : NULL;
        YAMD_CHECK(node && node->first_child);
        if (node && node->first_child) YAMD_CHECK_INT(node->first_child->type, YAMD_MATH_FRAC);
        YAMD_CHECK(dump && strstr(dump, "frac") != NULL);
        YAMD_CHECK(box && count_boxes_type(box, YAMD_BOX_FRAC) == 1 &&
                   count_boxes_type(box, YAMD_BOX_RULE) >= 1 &&
                   count_boxes_type(box, YAMD_BOX_FRAME) == 0);
        free(dump);
        yamd_box_free(box);
        yamd_math_free(node);
    }
    {
        const char *tex = "\\unknownams{x}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        YAMD_CHECK(node && node->first_child && node->first_child->text);
        if (node && node->first_child && node->first_child->text)
            YAMD_CHECK_STR(node->first_child->text, "\\unknownams");
        yamd_math_free(node);
    }
    {
        static const char *const bad[] = {
            "\\cancel{", "\\bbox[red{x}", "\\bbox[red]", "\\binom{a}", "\\bbox", "\\overline{"
        };
        size_t k;
        for (k = 0; k < sizeof bad / sizeof bad[0]; k++) {
            yamd_math_error err;
            yamd_math_node *node = yamd_math_parse(bad[k], strlen(bad[k]), &err);
            YAMD_CHECK(node == NULL);
            YAMD_CHECK(err.set != 0);
            yamd_math_free(node);
        }
    }
}

static void case_m11x_layout_geometry(void) {
    /* FR-MATH-003 */
    {
        const char *tex = "\\bbox{y}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        box_hit hits[4];
        int nh = 0;
        collect_hits(box, YAMD_BOX_FRAME, 0.0, 0.0, hits, 4, &nh);
        YAMD_CHECK(box != NULL && nh == 1);
        if (box && nh == 1) {
            const yamd_box *frame = hits[0].box;
            const yamd_box *content = frame->first_child;
            double content_x, content_y, content_right, content_bottom;
            YAMD_CHECK(content != NULL);
            YAMD_CHECK_NEAR(frame->size, 1.0, 0.01);
            YAMD_CHECK_INT(frame->role, YAMD_BOX_ROLE_NONE);
            if (content) {
                content_x = hits[0].x + content->x;
                content_y = hits[0].y + content->y;
                content_right = content_x + content->w;
                content_bottom = content_y + content->h;
                YAMD_CHECK(frame->w > content->w + 4.0);
                YAMD_CHECK(frame->h > content->h + 4.0);
                YAMD_CHECK(hits[0].x < content_x);
                YAMD_CHECK(hits[0].x + frame->w > content_right);
                YAMD_CHECK(hits[0].y < content_y);
                YAMD_CHECK(hits[0].y + frame->h > content_bottom);
                YAMD_CHECK(content->x > frame->size);
            }
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }
    {
        const char *tex = "\\bbox[padding:0.5em]{y}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        box_hit hits[4];
        int nh = 0;
        collect_hits(box, YAMD_BOX_FRAME, 0.0, 0.0, hits, 4, &nh);
        YAMD_CHECK(nh == 1 && box);
        if (nh == 1 && box && hits[0].box->first_child) {
            double added = hits[0].box->w - hits[0].box->first_child->w;
            YAMD_CHECK_NEAR(added, 16.0, 0.01);
            YAMD_CHECK(count_boxes_type(box, YAMD_BOX_TEXT) == 1);
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }
    {
        const char *ct = "\\cancel{x+y}", *bt = "\\bcancel{x+y}";
        yamd_math_node *cn = yamd_math_parse(ct, strlen(ct), NULL);
        yamd_math_node *bn = yamd_math_parse(bt, strlen(bt), NULL);
        yamd_box *cb = cn ? yamd_math_layout(cn) : NULL;
        yamd_box *bb = bn ? yamd_math_layout(bn) : NULL;
        box_hit cl[4], bl[4], texts[16];
        int ncl = 0, nbl = 0, ntx = 0, k;
        double min_x, max_x, min_y, max_y;
        collect_hits(cb, YAMD_BOX_LINE_SEG, 0.0, 0.0, cl, 4, &ncl);
        collect_hits(bb, YAMD_BOX_LINE_SEG, 0.0, 0.0, bl, 4, &nbl);
        collect_hits(cb, YAMD_BOX_TEXT, 0.0, 0.0, texts, 16, &ntx);
        YAMD_CHECK(cb && bb && ncl == 1 && nbl == 1 && ntx == 3);
        if (cb && bb && ncl == 1 && nbl == 1 && ntx == 3) {
            char *s1, *s2;
            YAMD_CHECK_INT(cl[0].box->checked, 1);
            YAMD_CHECK_INT(bl[0].box->checked, 0);
            YAMD_CHECK(cl[0].box->w > 0.0 && cl[0].box->h > 0.0);
            YAMD_CHECK_NEAR(cl[0].box->w, bl[0].box->w, 0.001);
            YAMD_CHECK_NEAR(cl[0].box->h, bl[0].box->h, 0.001);
            min_x = max_x = texts[0].x;
            min_y = max_y = texts[0].y;
            for (k = 0; k < ntx; k++) {
                double r = texts[k].x + texts[k].box->w;
                double b = texts[k].y + texts[k].box->h;
                if (texts[k].x < min_x) min_x = texts[k].x;
                if (texts[k].y < min_y) min_y = texts[k].y;
                if (r > max_x) max_x = r;
                if (b > max_y) max_y = b;
            }
            YAMD_CHECK(cl[0].x <= min_x && cl[0].x + cl[0].box->w >= max_x);
            YAMD_CHECK(cl[0].y <= min_y && cl[0].y + cl[0].box->h >= max_y);
            s1 = yamd_box_snapshot(cb);
            s2 = yamd_box_snapshot(bb);
            YAMD_CHECK(s1 && s2 && strcmp(s1, s2) != 0);
            if (s1) YAMD_CHECK(strstr(s1, "line_seg") != NULL && strstr(s1, "dir=1") != NULL);
            if (s2) YAMD_CHECK(strstr(s2, "dir=0") != NULL);
            free(s1);
            free(s2);
        }
        yamd_box_free(cb);
        yamd_box_free(bb);
        yamd_math_free(cn);
        yamd_math_free(bn);
    }
    {
        const char *tex = "\\binom{n+1}{k}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        const yamd_box *stack = find_stack_matrix(box);
        box_hit lp, rp, np, kp;
        int hlp = find_text_hit(box, "(", &lp);
        int hrp = find_text_hit(box, ")", &rp);
        int hnp = find_text_hit(box, "n", &np);
        int hkp = find_text_hit(box, "k", &kp);
        YAMD_CHECK(box && stack != NULL && hlp && hrp && hnp && hkp);
        YAMD_CHECK(count_boxes_type(box, YAMD_BOX_RULE) == 0);
        YAMD_CHECK(count_boxes_type(box, YAMD_BOX_FRAC) == 0);
        if (stack) {
            const yamd_box *top = stack->first_child, *bot = top ? top->next : NULL;
            YAMD_CHECK(top != NULL && bot != NULL && bot->next == NULL);
            if (top && bot) {
                YAMD_CHECK(top->y + top->h < bot->y);
                YAMD_CHECK(top->x >= 0.0 && bot->x >= 0.0);
            }
        }
        if (hlp && hrp && hnp && hkp) {
            YAMD_CHECK(np.y + np.box->h < kp.y);
            YAMD_CHECK(lp.x < np.x);
            YAMD_CHECK(rp.x > kp.x + kp.box->w);
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }
    {
        const char *ot = "\\overline{AB}", *ut = "\\underline{u}";
        yamd_math_node *on = yamd_math_parse(ot, strlen(ot), NULL);
        yamd_math_node *un = yamd_math_parse(ut, strlen(ut), NULL);
        yamd_box *ob = on ? yamd_math_layout(on) : NULL;
        yamd_box *ub = un ? yamd_math_layout(un) : NULL;
        box_hit orule[4], urule[4], at, uh;
        int no = 0, nu = 0, ha, hu;
        collect_hits(ob, YAMD_BOX_RULE, 0.0, 0.0, orule, 4, &no);
        collect_hits(ub, YAMD_BOX_RULE, 0.0, 0.0, urule, 4, &nu);
        ha = find_text_hit(ob, "A", &at);
        hu = find_text_hit(ub, "u", &uh);
        YAMD_CHECK(ob && ub && no == 1 && nu == 1 && ha && hu);
        if (no == 1 && ha) {
            YAMD_CHECK(orule[0].y + orule[0].box->h <= at.y);
            YAMD_CHECK(orule[0].box->w >= 15.99);
        }
        if (nu == 1 && hu)
            YAMD_CHECK(urule[0].y >= uh.y + uh.box->h);
        yamd_box_free(ob);
        yamd_box_free(ub);
        yamd_math_free(on);
        yamd_math_free(un);
    }
}

static void case_m11x_svg_and_exports(void) {
    /* FR-MATH-003 */
    static const char *const texes[] = {
        "\\bbox{\\cancel{x+1}}", "\\bcancel{x}", "\\bbox[red]{y+1}",
        "\\binom{n}{k}", "\\overline{AB}", "\\underline{u}"
    };
    size_t i;
    for (i = 0; i < sizeof texes / sizeof texes[0]; i++) {
        yamd_math_node *node = yamd_math_parse(texes[i], strlen(texes[i]), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        yamd_md_buf svg;
        yamd_md_buf_init(&svg);
        if (box) yamd_svg_render_math(box, &svg, NULL);
        YAMD_CHECK(box != NULL && svg.data != NULL);
        if (svg.data) {
            size_t len = strlen(svg.data);
            YAMD_CHECK(len >= 6 && strcmp(svg.data + len - 6, "</svg>") == 0);
            YAMD_CHECK(strstr(svg.data, "nan") == NULL && strstr(svg.data, "inf") == NULL);
            if (i == 0) {
                const char *ln = strstr(svg.data, "<line ");
                double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;
                YAMD_CHECK(count_substr(svg.data, "<rect") >= 4);
                YAMD_CHECK(ln != NULL);
                if (ln) {
                    YAMD_CHECK_INT(sscanf(ln, "<line x1=\"%lf\" y1=\"%lf\" x2=\"%lf\" y2=\"%lf\"",
                                          &x1, &y1, &x2, &y2), 4);
                    YAMD_CHECK(x2 > x1 && y1 > y2);
                }
            }
            if (i == 1) {
                const char *ln = strstr(svg.data, "<line ");
                double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;
                YAMD_CHECK(ln != NULL);
                if (ln) {
                    YAMD_CHECK_INT(sscanf(ln, "<line x1=\"%lf\" y1=\"%lf\" x2=\"%lf\" y2=\"%lf\"",
                                          &x1, &y1, &x2, &y2), 4);
                    YAMD_CHECK(x2 > x1 && y2 > y1);
                }
            }
            if (i == 2 || i == 4 || i == 5) YAMD_CHECK(strstr(svg.data, "<rect") != NULL);
        }
        yamd_md_buf_free(&svg);
        yamd_box_free(box);
        yamd_math_free(node);
    }
    {
        const char *md = "$$\n\\bbox{\\cancel{x+1}} + \\binom{n}{k} + \\overline{AB} + \\underline{u}\n$$\n";
        yamd_html_export_options opts;
        char *html = NULL, err[256];
        size_t html_len = 0;
        yamd_html_export_options_init(&opts);
        YAMD_CHECK_INT(yamd_export_html(md, strlen(md), &opts, &html, &html_len, err, sizeof err), 1);
        YAMD_CHECK(html != NULL);
        if (html) {
            YAMD_CHECK(strstr(html, "<svg") != NULL);
            YAMD_CHECK(strstr(html, "<line ") != NULL);
            YAMD_CHECK(strstr(html, "<rect") != NULL);
            YAMD_CHECK(strstr(html, "</svg>") != NULL);
        }
        free(html);
    }
    {
        const char *md = "$$\n\\cancel{x} + \\bbox[red]{y}\n$$\n";
        char *tex = NULL, err[256];
        size_t tex_len = 0;
        YAMD_CHECK_INT(yamd_export_latex(md, strlen(md), 0, &tex, &tex_len, err, sizeof err), 1);
        YAMD_CHECK(tex != NULL);
        if (tex) {
            YAMD_CHECK(strstr(tex, "\\cancel{x}") != NULL);
            YAMD_CHECK(strstr(tex, "\\bbox[red]{y}") != NULL);
        }
        free(tex);
    }
}

static void case_m11x_screen_pixels(void) {
    /* FR-MATH-003 */
    yamd_rgba ink;
    yamd_theme th;
    {
        yamd_canvas c;
        yamd_box *r;
        box_hit fh[4];
        int nf = 0;
        r = render_tex_pixels("\\bbox{x+y}", 0, &c, &th);
        ink = yamd_theme_color(&th, YAMD_THEME_TEXT);
        collect_hits(r, YAMD_BOX_FRAME, 0.0, 0.0, fh, 4, &nf);
        YAMD_CHECK(r != NULL && nf == 1);
        if (r && nf == 1) {
            yamd_rgba bg = yamd_theme_color(&th, YAMD_THEME_BACKGROUND);
            double sx = 20.0 + fh[0].x, sy = 20.0 + fh[0].y;
            double w = fh[0].box->w, h = fh[0].box->h;
            int npx = count_non_bg(&c, bg);
            YAMD_CHECK(npx > 40);
            YAMD_CHECK(npx < (int)(w * h * 0.6));
            YAMD_CHECK(near_color(&c, sx + 0.5, sy + h * 0.5, 1, ink));
            YAMD_CHECK(near_color(&c, sx + w - 0.5, sy + h * 0.5, 1, ink));
            YAMD_CHECK(near_color(&c, sx + w * 0.5, sy + 0.5, 1, ink));
            YAMD_CHECK(near_color(&c, sx + w * 0.5, sy + h - 0.5, 1, ink));
            YAMD_CHECK(color_same(yamd_canvas_at(&c, (int)(sx + w * 0.5), (int)(sy + h * 0.5)), bg));
        }
        yamd_box_free(r);
        yamd_canvas_free(&c);
    }
    {
        yamd_canvas plain_c, box_c;
        yamd_theme plain_t, box_t;
        yamd_box *plain = render_tex_pixels("x+y", 1, &plain_c, &plain_t);
        yamd_box *boxed = render_tex_pixels("\\bbox{x+y}", 1, &box_c, &box_t);
        yamd_rgba pbg = yamd_theme_color(&plain_t, YAMD_THEME_BACKGROUND);
        yamd_rgba bbg = yamd_theme_color(&box_t, YAMD_THEME_BACKGROUND);
        int pn = plain ? count_non_bg(&plain_c, pbg) : 0;
        int bn = boxed ? count_non_bg(&box_c, bbg) : 0;
        YAMD_CHECK(plain != NULL && boxed != NULL);
        YAMD_CHECK(bn > pn + 40);
        yamd_box_free(plain);
        yamd_box_free(boxed);
        yamd_canvas_free(&plain_c);
        yamd_canvas_free(&box_c);
    }
    {
        yamd_canvas cc, bc;
        yamd_theme ct, bt;
        yamd_box *cr = render_tex_pixels("\\cancel{x+y}", 0, &cc, &ct);
        yamd_box *br = render_tex_pixels("\\bcancel{x+y}", 0, &bc, &bt);
        box_hit cl[4], bl[4];
        int ncl = 0, nbl = 0;
        collect_hits(cr, YAMD_BOX_LINE_SEG, 0.0, 0.0, cl, 4, &ncl);
        collect_hits(br, YAMD_BOX_LINE_SEG, 0.0, 0.0, bl, 4, &nbl);
        YAMD_CHECK(cr && br && ncl == 1 && nbl == 1);
        if (cr && br && ncl == 1 && nbl == 1) {
            yamd_rgba cink = yamd_theme_color(&ct, YAMD_THEME_TEXT);
            yamd_rgba bink = yamd_theme_color(&bt, YAMD_THEME_TEXT);
            yamd_rgba cbg = yamd_theme_color(&ct, YAMD_THEME_BACKGROUND);
            yamd_rgba bbg = yamd_theme_color(&bt, YAMD_THEME_BACKGROUND);
            double cx = 20.0 + cl[0].x, cy = 20.0 + cl[0].y;
            double bx = 20.0 + bl[0].x, by = 20.0 + bl[0].y;
            double cw = cl[0].box->w, ch = cl[0].box->h;
            double bw = bl[0].box->w, bh = bl[0].box->h;
            YAMD_CHECK(count_non_bg(&cc, cbg) > 30);
            YAMD_CHECK(count_non_bg(&bc, bbg) > 30);
            /* `/`: bottom-left and top-right corners are ink; top-left is page. */
            YAMD_CHECK(near_color(&cc, cx + cw * 0.15, cy + ch * 0.85, 2, cink));
            YAMD_CHECK(near_color(&cc, cx + cw * 0.85, cy + ch * 0.15, 2, cink));
            YAMD_CHECK(near_color(&cc, cx + cw * 0.12, cy + ch * 0.12, 1, cbg));
            /* `\`: top-left and bottom-right corners are ink; top-right is page. */
            YAMD_CHECK(near_color(&bc, bx + bw * 0.15, by + bh * 0.15, 2, bink));
            YAMD_CHECK(near_color(&bc, bx + bw * 0.85, by + bh * 0.85, 2, bink));
            YAMD_CHECK(near_color(&bc, bx + bw * 0.88, by + bh * 0.12, 1, bbg));
        }
        yamd_box_free(cr);
        yamd_box_free(br);
        yamd_canvas_free(&cc);
        yamd_canvas_free(&bc);
    }
    {
        yamd_canvas plain_c, can_c;
        yamd_theme plain_t, can_t;
        yamd_box *plain = render_tex_pixels("x+y", 1, &plain_c, &plain_t);
        yamd_box *cancelled = render_tex_pixels("\\cancel{x+y}", 1, &can_c, &can_t);
        yamd_rgba pbg = yamd_theme_color(&plain_t, YAMD_THEME_BACKGROUND);
        yamd_rgba cbg = yamd_theme_color(&can_t, YAMD_THEME_BACKGROUND);
        int pn = plain ? count_non_bg(&plain_c, pbg) : 0;
        int cn = cancelled ? count_non_bg(&can_c, cbg) : 0;
        YAMD_CHECK(plain != NULL && cancelled != NULL);
        YAMD_CHECK(cn > pn);
        yamd_box_free(plain);
        yamd_box_free(cancelled);
        yamd_canvas_free(&plain_c);
        yamd_canvas_free(&can_c);
    }
}

static void case_m11x_oom_sweep(void) {
    /* FR-MATH-003 */
    static const char *const texes[] = {
        "\\bbox{\\cancel{\\frac{a}{b}}}",
        "\\binom{\\bbox[red]{n}}{\\cancel{k}}",
        "\\underline{\\overline{x}}"
    };
    size_t t;
    (void)yamd_math_test_fail_alloc_after(-1);
    for (t = 0; t < sizeof texes / sizeof texes[0]; t++) {
        const char *tex = texes[t];
        size_t len = strlen(tex);
        yamd_math_node *ast = yamd_math_parse(tex, len, NULL);
        int p_null = 0, p_ok = 0, l_null = 0, l_ok = 0, n;
        YAMD_CHECK(ast != NULL);
        for (n = 0; n < 220; n++) {
            yamd_math_node *node;
            yamd_math_error err;
            memset(&err, 0, sizeof err);
            (void)yamd_math_test_fail_alloc_after(n);
            node = yamd_math_parse(tex, len, &err);
            (void)yamd_math_test_fail_alloc_after(-1);
            if (node) {
                p_ok++;
                YAMD_CHECK_INT(node->type, YAMD_MATH_ROW);
            } else {
                p_null++;
            }
            yamd_math_free(node);
        }
        YAMD_CHECK(p_null > 0 && p_ok > 0);
        if (ast) {
            for (n = 0; n < 220; n++) {
                yamd_box *box;
                (void)yamd_math_test_fail_alloc_after(n);
                box = yamd_math_layout(ast);
                (void)yamd_math_test_fail_alloc_after(-1);
                if (box) {
                    l_ok++;
                    YAMD_CHECK(isfinite(box->w) && isfinite(box->h));
                    YAMD_CHECK(box->w >= 0.0 && box->h >= 0.0);
                } else {
                    l_null++;
                }
                yamd_box_free(box);
            }
            YAMD_CHECK(l_null > 0 && l_ok > 0);
        }
        yamd_math_free(ast);
    }
    (void)yamd_math_test_fail_alloc_after(-1);
    for (t = 0; t < sizeof texes / sizeof texes[0]; t++) {
        yamd_math_node *node = yamd_math_parse(texes[t], strlen(texes[t]), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        YAMD_CHECK(node != NULL && box != NULL);
        if (box) {
            YAMD_CHECK(box->w > 0.0 && box->h > 0.0);
            if (t == 0)
                YAMD_CHECK(count_boxes_type(box, YAMD_BOX_FRAME) == 1 &&
                           count_boxes_type(box, YAMD_BOX_LINE_SEG) == 1);
            if (t == 1)
                YAMD_CHECK(count_boxes_type(box, YAMD_BOX_FRAME) == 1 &&
                           count_boxes_type(box, YAMD_BOX_LINE_SEG) == 1);
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }
    (void)yamd_math_test_fail_alloc_after(-1);
}

static int pdf_vector_counts(const char *md, int *fills, int *strokes) {
    unsigned char *raw = NULL;
    size_t raw_len = 0, i = 0;
    char err[256];
    yamd_md_buf logical;
    int ok = 0;

    *fills = 0;
    *strokes = 0;
    yamd_md_buf_init(&logical);
    if (!yamd_export_pdf(md, strlen(md), NULL, NULL, NULL, NULL, NULL, &raw, &raw_len,
                         err, sizeof err)) {
        free(raw);
        return 0;
    }
    while (i + 8 <= raw_len) {
        if (memcmp(raw + i, "\nstream\n", 8) == 0) {
            size_t hstart = i > 255 ? i - 255 : 0, hlen = i - hstart;
            size_t data_start = i + 8, n;
            char hdr[256];
            char *scan, *last_len = NULL;
            memcpy(hdr, raw + hstart, hlen);
            hdr[hlen] = '\0';
            scan = hdr;
            while ((scan = strstr(scan, "/Length ")) != NULL) {
                last_len = scan;
                scan += 8;
            }
            if (!last_len) {
                i++;
                continue;
            }
            if (strstr(last_len, "/Length1") || strstr(last_len, "/Subtype")) {
                i = data_start;
                continue;
            }
            n = (size_t)strtoul(last_len + 8, NULL, 10);
            if (data_start + n > raw_len) break;
            if (strstr(last_len, "/Filter /FlateDecode")) {
                if (n >= 6 && raw[data_start] == 0x78) {
                    unsigned char *dec = NULL;
                    size_t dec_len = 0;
                    if (yamd_inflate_raw(raw + data_start + 2, n - 2, &dec, &dec_len)) {
                        (void)yamd_md_buf_append(&logical, (const char *)dec, dec_len);
                        free(dec);
                    }
                }
            } else {
                (void)yamd_md_buf_append(&logical, (const char *)raw + data_start, n);
            }
            i = data_start + n;
            continue;
        }
        i++;
    }
    if (logical.data) {
        *fills = count_substr(logical.data, " re f\n");
        *strokes = count_substr(logical.data, " l S Q");
        ok = 1;
    }
    yamd_md_buf_free(&logical);
    free(raw);
    return ok;
}

static void case_m11x_pdf_vectors(void) {
    /* FR-MATH-003 */
    int base_fills = 0, base_strokes = 0;
    int box_fills = 0, box_strokes = 0;
    int can_fills = 0, can_strokes = 0;
    int bcan_fills = 0, bcan_strokes = 0;
    int line_fills = 0, line_strokes = 0;

    YAMD_CHECK_INT(pdf_vector_counts("$$\nx\n$$\n", &base_fills, &base_strokes), 1);
    YAMD_CHECK_INT(pdf_vector_counts("$$\n\\bbox{x}\n$$\n", &box_fills, &box_strokes), 1);
    YAMD_CHECK_INT(pdf_vector_counts("$$\n\\cancel{x}\n$$\n", &can_fills, &can_strokes), 1);
    YAMD_CHECK_INT(pdf_vector_counts("$$\n\\bcancel{x}\n$$\n", &bcan_fills, &bcan_strokes), 1);
    YAMD_CHECK_INT(pdf_vector_counts("$$\n\\overline{x} + \\underline{y}\n$$\n",
                                     &line_fills, &line_strokes), 1);

    YAMD_CHECK_INT(box_fills - base_fills, 4);
    YAMD_CHECK(box_strokes == base_strokes);
    YAMD_CHECK(can_strokes > base_strokes);
    YAMD_CHECK(bcan_strokes > base_strokes);
    YAMD_CHECK(line_fills >= base_fills + 2);
}

static const yamd_test_case k_cases[] = {
    { "TC-M11X-001", "FR-MATH-003 扩展命令 AST 类型、属性参数隔离与 dump 结构", 1, case_m11x_parse_ast },
    { "TC-M11X-002", "FR-MATH-003 扩展命令盒型几何：边框包络、斜线跨度、二项堆叠与横线位置", 4, case_m11x_layout_geometry },
    { "TC-M11X-003", "FR-MATH-003 SVG 矢量边框/斜线与 HTML、LaTeX 导出链路", 1, case_m11x_svg_and_exports },
    { "TC-M11X-004", "FR-MATH-003 屏幕像素：bbox 四边与 cancel/bcancel 斜线方向真实绘制", 4, case_m11x_screen_pixels },
    { "TC-M11X-005", "FR-MATH-003 公式扩展解析与布局逐分配点 OOM 注入无泄漏恢复", 1, case_m11x_oom_sweep },
    { "TC-M11X-006", "FR-MATH-003 PDF 导出包含 bbox 四边填充与 cancel 矢量斜线描边", 1, case_m11x_pdf_vectors }
};

const yamd_test_suite yamd_suite_m11_math = {
    "m11_math", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
