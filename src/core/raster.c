#include "core/raster.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Sub-samples per pixel row. Four is the smallest count that makes a quarter
 * step visible on a diagonal and keeps a 12-pixel glyph under a thousand
 * samples; the coverage quantisation is 255/16 = 16 levels, which is below what
 * an 8-bit channel can show anyway. */
#define RASTER_SUB 4

typedef struct edge {
    double x0, y0;
    double x1, y1;
} edge;

typedef struct edge_list {
    edge *items;
    int count;
    int capacity;
} edge_list;

static int edge_push(edge_list *list, double x0, double y0, double x1, double y1) {
    if (list->count == list->capacity) {
        int next = list->capacity ? list->capacity * 2 : 64;
        edge *items = (edge *)realloc(list->items, (size_t)next * sizeof(*items));
        if (!items) return -1;
        list->items = items;
        list->capacity = next;
    }
    list->items[list->count].x0 = x0;
    list->items[list->count].y0 = y0;
    list->items[list->count].x1 = x1;
    list->items[list->count].y1 = y1;
    list->count++;
    return 0;
}

static void edge_list_free(edge_list *list) {
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

/* Appends the path as polygon edges in bitmap coordinates. Both the move and
 * the implicit closing segment are handled here: a contour's last point is
 * joined back to its first, which is why the path does not carry that edge. */
static int flatten(const yamd_path *path, double scale, double dx, double dy, edge_list *out) {
    double px = 0.0, py = 0.0;     /* current point */
    double sx = 0.0, sy = 0.0;     /* contour start */
    int open = 0;
    int i;

    for (i = 0; i < path->count; i++) {
        const yamd_path_command *c = &path->items[i];
        double ex = c->x1 * scale + dx;
        /* y is flipped here and only here: font units grow up, bitmap rows grow
         * down, so the pixel row of a point is `dy - y * scale` with `dy` set to
         * the bottom of the bitmap. */
        double ey = dy - c->y1 * scale;
        if (c->op == YAMD_PATH_MOVE) {
            if (open && edge_push(out, px, py, sx, sy)) return -1;
            sx = ex;
            sy = ey;
            px = ex;
            py = ey;
            open = 1;
        } else if (c->op == YAMD_PATH_LINE) {
            if (edge_push(out, px, py, ex, ey)) return -1;
            px = ex;
            py = ey;
        } else {
            /* Flattening a quadratic by its control polygon's length: the error
             * is bounded by the segment length, so a curve that is long on
             * screen gets more pieces and a tiny one gets two. Both ends are in
             * pixel space, so the count is a resolution, not a guess. */
            double cx = c->cx * scale + dx;
            double cy = dy - c->cy * scale;
            double chord = sqrt((cx - px) * (cx - px) + (cy - py) * (cy - py)) +
                           sqrt((ex - cx) * (ex - cx) + (ey - cy) * (ey - cy));
            double lx = px;
            double ly = py;
            int pieces = (int)(chord + 0.5);
            int k;
            if (pieces < 2) pieces = 2;
            if (pieces > 24) pieces = 24;
            for (k = 1; k <= pieces; k++) {
                double t = (double)k / (double)pieces;
                double mt = 1.0 - t;
                double bx = mt * mt * px + 2.0 * mt * t * cx + t * t * ex;
                double by = mt * mt * py + 2.0 * mt * t * cy + t * t * ey;
                if (edge_push(out, lx, ly, bx, by)) return -1;
                lx = bx;
                ly = by;
            }
            px = ex;
            py = ey;
        }
    }
    if (open && edge_push(out, px, py, sx, sy)) return -1;
    return 0;
}

/* Adds the coverage of the span [xa, xb) on one sub-scanline to `acc`. The
 * overlap is measured in pixels, so a span covering half of a pixel adds 0.5
 * there: a rectangle aligned to the grid adds exactly 1.0 per pixel per
 * sub-scanline, which is what makes the 255 in the snapshot exact instead of
 * "close to 255". */
static void add_span(double *acc, int width, double xa, double xb) {
    int ia;
    int ib;
    if (xb <= xa) return;
    if (xa < 0.0) xa = 0.0;
    if (xb > (double)width) xb = (double)width;
    if (xb <= xa) return;
    ia = (int)xa;
    ib = (int)xb;
    if (ib >= width) ib = width - 1;
    if (ia == ib) {
        acc[ia] += xb - xa;
        return;
    }
    acc[ia] += (double)(ia + 1) - xa;
    for (ia = ia + 1; ia < ib; ia++) acc[ia] += 1.0;
    acc[ib] += xb - (double)ib;
}

typedef struct crossing {
    double x;
    int dir;
} crossing;

static int crossing_cmp(const void *a, const void *b) {
    double xa = ((const crossing *)a)->x;
    double xb = ((const crossing *)b)->x;
    if (xa < xb) return -1;
    if (xa > xb) return 1;
    /* A tie is not a real fill boundary: at a shared vertex the two edges
     * cancel, and leaving the order to qsort would make the result depend on
     * the C library. Order by direction so the pair cancels deterministically. */
    return ((const crossing *)a)->dir - ((const crossing *)b)->dir;
}

int yamd_raster_glyph(const yamd_face *face, uint32_t gid, double px_per_em, int pad,
                      yamd_bitmap *bitmap, double *origin_x, double *origin_y) {
    yamd_path path;
    edge_list edges;
    double xmin = 0.0, ymin = 0.0, xmax = 0.0, ymax = 0.0;
    double scale;
    double *acc = NULL;
    crossing *crossings = NULL;
    int crossings_cap = 0;
    int width;
    int height;
    int row;
    int sub;
    int i;
    int rc = -1;
    int upem;

    if (!bitmap) return -1;
    memset(bitmap, 0, sizeof(*bitmap));
    if (origin_x) *origin_x = 0.0;
    if (origin_y) *origin_y = 0.0;
    if (!face || px_per_em <= 0.0) return 1;
    if (pad < 0) pad = 0;
    if (pad > 8) pad = 8;

    upem = yamd_face_units_per_em(face);
    if (upem <= 0) return 1;
    scale = px_per_em / (double)upem;

    memset(&path, 0, sizeof(path));
    memset(&edges, 0, sizeof(edges));
    if (yamd_face_outline(face, gid, &path) != 0) {
        yamd_path_free(&path);
        return 1;
    }
    /* Bounds come from the glyph record rather than from the path: a renderer
     * needs the box before it has flattened anything, and the two agree by the
     * format's own definition. */
    if (yamd_face_glyph_bounds(face, gid, &xmin, &ymin, &xmax, &ymax) != 0) {
        yamd_path_free(&path);
        return 1;
    }

    width = (int)ceil((xmax - xmin) * scale) + pad * 2;
    height = (int)ceil((ymax - ymin) * scale) + pad * 2;
    if (width <= 0 || height <= 0) {
        yamd_path_free(&path);
        return 1;
    }
    if (width > 4096 || height > 4096) {
        yamd_path_free(&path);
        return -1;
    }

    /* The bitmap's left edge is the left of the bounding box (minus padding),
     * and its bottom edge is the font's y = 0 plus padding. Both offsets are
     * computed once, from the box the glyph record declares. */
    if (flatten(&path, scale, (double)pad - xmin * scale, (double)pad + ymax * scale, &edges)) {
        goto done;
    }
    if (origin_x) *origin_x = (double)pad - xmin * scale;
    if (origin_y) *origin_y = (double)pad + ymax * scale;

    bitmap->pixels = (unsigned char *)calloc((size_t)width * (size_t)height, 1);
    acc = (double *)calloc((size_t)width, sizeof(*acc));
    crossings = (crossing *)calloc((size_t)edges.count + 1, sizeof(*crossings));
    if (!bitmap->pixels || !acc || !crossings) goto done;
    crossings_cap = edges.count + 1;

    for (row = 0; row < height; row++) {
        memset(acc, 0, (size_t)width * sizeof(*acc));
        for (sub = 0; sub < RASTER_SUB; sub++) {
            double y = (double)row + ((double)sub + 0.5) / (double)RASTER_SUB;
            int n = 0;
            int winding = 0;
            for (i = 0; i < edges.count; i++) {
                const edge *e = &edges.items[i];
                double t;
                if (e->y0 == e->y1) continue; /* horizontal edges cross nothing */
                if ((y >= e->y0 && y >= e->y1) || (y < e->y0 && y < e->y1)) continue;
                t = (y - e->y0) / (e->y1 - e->y0);
                if (n >= crossings_cap) break;
                crossings[n].x = e->x0 + t * (e->x1 - e->x0);
                /* The edge's direction is the actual winding: TrueType fills by
                 * nonzero, so a counter-clockwise contour subtracts. */
                crossings[n].dir = e->y1 > e->y0 ? 1 : -1;
                n++;
            }
            if (n < 2) continue;
            qsort(crossings, (size_t)n, sizeof(*crossings), crossing_cmp);
            for (i = 0; i + 1 < n; i++) {
                winding += crossings[i].dir;
                if (winding != 0) add_span(acc, width, crossings[i].x, crossings[i + 1].x);
            }
        }
        for (i = 0; i < width; i++) {
            double v = acc[i] * (255.0 / (double)RASTER_SUB) + 0.5;
            if (v <= 0.0) continue;
            if (v >= 255.0) v = 255.0;
            bitmap->pixels[(size_t)row * (size_t)width + (size_t)i] = (unsigned char)v;
        }
    }
    bitmap->width = width;
    bitmap->height = height;
    rc = 0;

done:
    if (rc != 0) {
        free(bitmap->pixels);
        bitmap->pixels = NULL;
        bitmap->width = 0;
        bitmap->height = 0;
    }
    free(acc);
    free(crossings);
    edge_list_free(&edges);
    yamd_path_free(&path);
    return rc;
}

void yamd_bitmap_free(yamd_bitmap *bitmap) {
    if (!bitmap) return;
    free(bitmap->pixels);
    bitmap->pixels = NULL;
    bitmap->width = 0;
    bitmap->height = 0;
}

unsigned yamd_bitmap_at(const yamd_bitmap *bitmap, int x, int y) {
    if (!bitmap || !bitmap->pixels) return 0;
    if (x < 0 || y < 0 || x >= bitmap->width || y >= bitmap->height) return 0;
    return bitmap->pixels[(size_t)y * (size_t)bitmap->width + (size_t)x];
}

int yamd_bitmap_blit_max(yamd_bitmap *dst, const yamd_bitmap *src, int x, int y) {
    int row;
    int col;

    if (!dst || !src || !dst->pixels || !src->pixels) return -1;
    if (x < 0 || y < 0 || x + src->width > dst->width || y + src->height > dst->height) return -1;
    for (row = 0; row < src->height; row++) {
        for (col = 0; col < src->width; col++) {
            unsigned char *d = &dst->pixels[(size_t)(y + row) * (size_t)dst->width +
                                            (size_t)(x + col)];
            unsigned char s = src->pixels[(size_t)row * (size_t)src->width + (size_t)col];
            if (s > *d) *d = s;
        }
    }
    return 0;
}
