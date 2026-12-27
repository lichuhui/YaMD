#include "core/font_file.h"
#include "support/path.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#else
#  include <fcntl.h>
#  include <pthread.h>
#  include <sys/mman.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

/* ---------- big-endian reads ----------
 *
 * Every read goes through one of these, and every one of them takes the whole
 * buffer: a font is untrusted input (it comes from disk, possibly from another
 * machine), so a table offset is a claim to be checked, not a pointer. The
 * pattern below - `off > len || n > len - off` - is written that way on purpose:
 * `off + n > len` overflows near SIZE_MAX and would pass. */

static int face_u8(const unsigned char *d, size_t len, size_t off, unsigned *out) {
    if (off >= len) return -1;
    *out = d[off];
    return 0;
}

static int face_u16(const unsigned char *d, size_t len, size_t off, unsigned *out) {
    if (off > len || 2u > len - off) return -1;
    *out = ((unsigned)d[off] << 8) | (unsigned)d[off + 1];
    return 0;
}

static int face_s16(const unsigned char *d, size_t len, size_t off, int *out) {
    unsigned v;
    if (face_u16(d, len, off, &v)) return -1;
    *out = (v & 0x8000u) ? (int)v - 0x10000 : (int)v;
    return 0;
}

static int face_u32(const unsigned char *d, size_t len, size_t off, uint32_t *out) {
    if (off > len || 4u > len - off) return -1;
    *out = ((uint32_t)d[off] << 24) | ((uint32_t)d[off + 1] << 16) |
           ((uint32_t)d[off + 2] << 8) | (uint32_t)d[off + 3];
    return 0;
}

static uint32_t face_tag(const unsigned char *d, size_t off) {
    return ((uint32_t)d[off] << 24) | ((uint32_t)d[off + 1] << 16) |
           ((uint32_t)d[off + 2] << 8) | (uint32_t)d[off + 3];
}

#define FACE_TAG(a, b, c, d)                                                            \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

/* ---------- the face ---------- */

typedef struct face_table {
    uint32_t tag;
    uint32_t checksum;
    size_t offset;
    size_t length;
} face_table;

struct yamd_face {
    int refs;
    unsigned char *data;
    size_t len;
    int mapped;                 /* data is a read-only OS file mapping */
    size_t dir_off;             /* offset of the sfnt directory in data */
    unsigned char *standalone;  /* lazy standalone sfnt for PDF embedding */
    size_t standalone_len;

    face_table *tables;
    int table_count;

    int units_per_em;
    int index_to_loc_format;

    int ascent;
    int descent; /* positive below the baseline */
    int line_gap;
    int hmetric_count;

    int glyph_count;

    int has_glyf;
    size_t hmtx_off;
    size_t loca_off;
    size_t loca_len;
    size_t glyf_off;
    size_t glyf_len;

    /* The cmap subtable the lookup uses, already chosen and bounds-checked. */
    size_t sub_off;
    size_t sub_len;
    unsigned sub_format;

    char *family;
};

const char *yamd_path_op_name(int op) {
    switch (op) {
    case YAMD_PATH_MOVE: return "move";
    case YAMD_PATH_LINE: return "line";
    case YAMD_PATH_QUAD: return "quad";
    default: return "?";
    }
}

const char *yamd_face_status_name(yamd_face_status status) {
    switch (status) {
    case YAMD_FACE_OK: return "ok";
    case YAMD_FACE_OUT_OF_MEMORY: return "out of memory";
    case YAMD_FACE_TOO_SHORT: return "too short";
    case YAMD_FACE_NOT_SFNT: return "not sfnt";
    case YAMD_FACE_NO_TABLE: return "missing table";
    case YAMD_FACE_TABLE_TRUNCATED: return "table truncated";
    case YAMD_FACE_BAD_GLYPH: return "bad glyph";
    default: return "?";
    }
}

static int path_push(yamd_path *path, int op, double x1, double y1, double cx, double cy) {
    if (path->count == path->capacity) {
        int next = path->capacity ? path->capacity * 2 : 32;
        yamd_path_command *items =
            (yamd_path_command *)realloc(path->items, (size_t)next * sizeof(*items));
        if (!items) return -1;
        path->items = items;
        path->capacity = next;
    }
    path->items[path->count].op = op;
    path->items[path->count].x1 = x1;
    path->items[path->count].y1 = y1;
    path->items[path->count].cx = cx;
    path->items[path->count].cy = cy;
    path->count++;
    return 0;
}

void yamd_path_free(yamd_path *path) {
    if (!path) return;
    free(path->items);
    path->items = NULL;
    path->count = 0;
    path->capacity = 0;
}

static const face_table *face_find(const yamd_face *face, uint32_t tag) {
    int i;
    for (i = 0; i < face->table_count; i++) {
        if (face->tables[i].tag == tag) return &face->tables[i];
    }
    return NULL;
}

/* ---------- name ---------- */

/* A UTF-16BE run in a `name` record. Surrogate pairs are decoded because a
 * family name is user-visible text and a CJK family name is exactly where they
 * show up; bytes that are not a valid pair become U+FFFD rather than shifting
 * everything after them. */
static void face_utf16be_to_utf8(const unsigned char *d, size_t len, size_t off, size_t bytes,
                                 char *out, size_t out_len) {
    size_t i = 0;
    size_t o = 0;
    while (i + 1 < bytes && o + 4 < out_len) {
        unsigned hi;
        unsigned cp;
        if (face_u16(d, len, off + i, &hi)) break;
        i += 2;
        if (hi >= 0xd800 && hi <= 0xdbff && i + 1 < bytes) {
            unsigned lo;
            if (face_u16(d, len, off + i, &lo) == 0 && lo >= 0xdc00 && lo <= 0xdfff) {
                i += 2;
                cp = 0x10000u + ((hi - 0xd800u) << 10) + (lo - 0xdc00u);
            } else {
                cp = 0xfffd;
            }
        } else if (hi >= 0xd800 && hi <= 0xdfff) {
            cp = 0xfffd;
        } else {
            cp = hi;
        }
        if (cp < 0x80) {
            out[o++] = (char)cp;
        } else if (cp < 0x800) {
            out[o++] = (char)(0xc0 | (cp >> 6));
            out[o++] = (char)(0x80 | (cp & 0x3f));
        } else if (cp < 0x10000) {
            out[o++] = (char)(0xe0 | (cp >> 12));
            out[o++] = (char)(0x80 | ((cp >> 6) & 0x3f));
            out[o++] = (char)(0x80 | (cp & 0x3f));
        } else {
            out[o++] = (char)(0xf0 | (cp >> 18));
            out[o++] = (char)(0x80 | ((cp >> 12) & 0x3f));
            out[o++] = (char)(0x80 | ((cp >> 6) & 0x3f));
            out[o++] = (char)(0x80 | (cp & 0x3f));
        }
    }
    out[o] = 0;
}

/* Latin-1 to UTF-8, for the Macintosh platform's family record. A MacRoman
 * name above 0x7f decodes to the wrong letter, which is a wrong name and not a
 * wrong face - the glyphs are unaffected, and rejecting the face over its label
 * would be worse. */
static void face_latin1_to_utf8(const unsigned char *d, size_t len, size_t off, size_t bytes,
                                char *out, size_t out_len) {
    size_t i;
    size_t o = 0;
    for (i = 0; i < bytes && o + 2 < out_len; i++) {
        unsigned c;
        if (face_u8(d, len, off + i, &c)) break;
        if (c < 0x80) {
            out[o++] = (char)c;
        } else {
            out[o++] = (char)(0xc0 | (c >> 6));
            out[o++] = (char)(0x80 | (c & 0x3f));
        }
    }
    out[o] = 0;
}

static int face_read_family(yamd_face *face, size_t name_off, size_t name_len) {
    unsigned count = 0;
    unsigned string_off = 0;
    unsigned i;
    size_t best = 0;       /* where the chosen record's string starts */
    unsigned best_len = 0;
    unsigned best_score = 0;
    unsigned best_platform = 3;

    if (face_u16(face->data, face->len, name_off + 2, &count)) return -1;
    if (face_u16(face->data, face->len, name_off + 4, &string_off)) return -1;

    for (i = 0; i < count; i++) {
        size_t rec = name_off + 6 + (size_t)i * 12;
        unsigned platform, language, name_id, length, offset;
        unsigned score;
        if (face_u16(face->data, face->len, rec + 0, &platform)) break;
        if (face_u16(face->data, face->len, rec + 4, &language)) break;
        if (face_u16(face->data, face->len, rec + 6, &name_id)) break;
        if (face_u16(face->data, face->len, rec + 8, &length)) break;
        if (face_u16(face->data, face->len, rec + 10, &offset)) break;
        if (name_id != 1) continue; /* 1 = family; 16 is the typographic name */
        /* A Windows English record is what a font is normally labelled with;
         * Unicode and Macintosh records are the fallbacks, in that order. */
        score = platform == 3 ? (language == 0x409 ? 3u : 2u) : (platform == 0 ? 2u : 1u);
        if (score <= best_score) continue;
        /* The string lives at name_off + string_off + offset, and the table's
         * declared length is the only bound there is. */
        if (string_off > name_len) continue;
        if ((size_t)offset > name_len - string_off) continue;
        if ((size_t)length > name_len - string_off - (size_t)offset) continue;
        best = name_off + string_off + offset;
        best_len = length;
        best_score = score;
        best_platform = platform;
    }
    if (!best_score) return 0;
    face->family = (char *)calloc(1, 256);
    if (!face->family) return -1;
    if (best_platform == 1) {
        face_latin1_to_utf8(face->data, face->len, best, best_len, face->family, 256);
    } else {
        face_utf16be_to_utf8(face->data, face->len, best, best_len, face->family, 256);
    }
    return 0;
}

/* ---------- cmap ---------- */

/* Picks one subtable. Format 12 wins over format 4 because it covers the
 * supplementary planes, and that is where emoji live: a face that has both has
 * the same BMP mapping in each, so choosing the wider one loses nothing. */
static int face_pick_cmap(yamd_face *face, size_t cmap_off, size_t cmap_len) {
    unsigned count = 0;
    unsigned i;
    int best_score = 0;

    if (face_u16(face->data, face->len, cmap_off + 2, &count)) return -1;
    for (i = 0; i < count; i++) {
        size_t rec = cmap_off + 4 + (size_t)i * 8;
        unsigned platform, encoding;
        uint32_t offset;
        unsigned format = 0;
        int score = 0;
        if (face_u16(face->data, face->len, rec + 0, &platform)) break;
        if (face_u16(face->data, face->len, rec + 2, &encoding)) break;
        if (face_u32(face->data, face->len, rec + 4, &offset)) break;
        if ((size_t)offset >= cmap_len) continue; /* the record points outside its own table */
        if (face_u16(face->data, face->len, cmap_off + offset, &format)) break;
        if (format == 12 && (platform == 3 ? encoding == 10 : platform == 0)) {
            score = 40;
        } else if (format == 4 && (platform == 3 ? encoding == 1 : platform == 0)) {
            score = 30;
        } else {
            continue;
        }
        if (score <= best_score) continue;
        best_score = score;
        face->sub_off = cmap_off + offset;
        face->sub_len = cmap_len - offset;
        face->sub_format = format;
    }
    return best_score ? 0 : -1;
}

static uint32_t face_cmap4(const yamd_face *face, uint32_t cp) {
    const unsigned char *d = face->data;
    size_t len = face->len;
    size_t base = face->sub_off;
    unsigned seg_x2 = 0;
    unsigned seg;
    unsigned i;

    if (cp > 0xffffu) return 0;
    if (face_u16(d, len, base + 6, &seg_x2)) return 0;
    seg = seg_x2 / 2;
    if (!seg) return 0;
    for (i = 0; i < seg; i++) {
        unsigned end_code, start_code, delta, range_off;
        if (face_u16(d, len, base + 14 + (size_t)i * 2, &end_code)) return 0;
        if (cp > end_code) continue;
        if (face_u16(d, len, base + 16 + (size_t)seg * 2 + (size_t)i * 2, &start_code)) return 0;
        if (cp < start_code) return 0;
        if (face_u16(d, len, base + 16 + (size_t)seg * 4 + (size_t)i * 2, &delta)) return 0;
        if (face_u16(d, len, base + 16 + (size_t)seg * 6 + (size_t)i * 2, &range_off)) return 0;
        if (range_off == 0) return (uint32_t)((cp + delta) & 0xffffu);
        {
            /* The glyph id lives in the same array the range offset is read
             * from, so the address is computed from the offset field's own
             * position - that is what the format means, not a trick. */
            size_t field = base + 16 + (size_t)seg * 6 + (size_t)i * 2;
            size_t at = field + range_off + (size_t)(cp - start_code) * 2;
            unsigned gid;
            if (face_u16(d, len, at, &gid)) return 0;
            if (gid == 0) return 0;
            return (uint32_t)((gid + delta) & 0xffffu);
        }
    }
    return 0;
}

static uint32_t face_cmap12(const yamd_face *face, uint32_t cp) {
    const unsigned char *d = face->data;
    size_t len = face->len;
    size_t base = face->sub_off;
    uint32_t groups = 0;
    uint32_t i;

    if (face_u32(d, len, base + 12, &groups)) return 0;
    for (i = 0; i < groups; i++) {
        size_t rec = base + 16 + (size_t)i * 12;
        uint32_t start, end, gid;
        if (face_u32(d, len, rec + 0, &start)) return 0;
        if (face_u32(d, len, rec + 4, &end)) return 0;
        if (face_u32(d, len, rec + 8, &gid)) return 0;
        if (cp < start) return 0; /* groups are sorted */
        if (cp > end) continue;
        return gid + (cp - start);
    }
    return 0;
}

/* ---------- glyf ---------- */

static size_t face_loca(const yamd_face *face, uint32_t gid) {
    size_t slot;
    if (!face->has_glyf) return 0;
    /* gid == glyph_count is a legal query: it is the sentinel that ends the
     * last glyph, which is why `loca` has one entry more than `maxp` says. */
    if (gid > (uint32_t)face->glyph_count) return 0;
    if (face->index_to_loc_format == 0) {
        unsigned v;
        slot = (size_t)gid * 2;
        /* The bound is on the slot inside `loca`, not on the file offset: the
         * table's length is what says whether this entry exists. */
        if (slot + 2 > face->loca_len) return 0;
        if (face_u16(face->data, face->len, face->loca_off + slot, &v)) return 0;
        return (size_t)v * 2;
    } else {
        uint32_t v;
        slot = (size_t)gid * 4;
        if (slot + 4 > face->loca_len) return 0;
        if (face_u32(face->data, face->len, face->loca_off + slot, &v)) return 0;
        return (size_t)v;
    }
}

static int face_outline_depth(const yamd_face *face, uint32_t gid, yamd_path *path, int depth);

static void face_emit_contour(yamd_path *path, const double *xs, const double *ys,
                              const unsigned char *on, int start, int end) {
    int n = end - start + 1;
    int first_on = -1;
    int first;
    int pos = 0;
    double sx, sy;
    int i;

    if (n <= 0) return;
    for (i = 0; i < n; i++) {
        if (on[start + i]) {
            first_on = i;
            break;
        }
    }
    if (first_on < 0) {
        /* A contour of nothing but off-curve points is legal: the outline
         * starts at the midpoint between the last and first, and every point
         * becomes a control point. */
        sx = (xs[start + n - 1] + xs[start]) / 2.0;
        sy = (ys[start + n - 1] + ys[start]) / 2.0;
        first = 0;
    } else {
        sx = xs[start + first_on];
        sy = ys[start + first_on];
        first = first_on + 1;
    }
    if (path_push(path, YAMD_PATH_MOVE, sx, sy, sx, sy)) return;

    while (pos < n) {
        int i0 = start + (first + pos) % n;
        if (on[i0]) {
            /* The last point of the walk is the point the contour started at,
             * so its segment is the closing one and the rasterizer adds it.
             * Emitting it here would draw that edge twice - harmless for a
             * fill, visible for a stroke, and a lie about the path's shape. */
            if (pos + 1 < n) {
                if (path_push(path, YAMD_PATH_LINE, xs[i0], ys[i0], 0.0, 0.0)) return;
            }
            pos++;
        } else {
            int i1 = start + (first + pos + 1) % n;
            if (on[i1]) {
                if (path_push(path, YAMD_PATH_QUAD, xs[i1], ys[i1], xs[i0], ys[i0])) return;
                pos += 2;
            } else {
                /* Two off points in a row: the curve passes through their
                 * midpoint, so that is where this segment ends. */
                double mx = (xs[i0] + xs[i1]) / 2.0;
                double my = (ys[i0] + ys[i1]) / 2.0;
                if (path_push(path, YAMD_PATH_QUAD, mx, my, xs[i0], ys[i0])) return;
                pos++;
            }
        }
    }
}

static int face_simple_outline(const yamd_face *face, size_t begin, yamd_path *path, int ncont) {
    const unsigned char *d = face->data;
    size_t len = face->len;
    int *ends = NULL;
    double *xs = NULL;
    double *ys = NULL;
    unsigned char *on = NULL;
    int points = 0;
    int i;
    int rc = -1;
    size_t at = begin + 10;
    unsigned instruction_len;
    unsigned char *flags = NULL;
    int x = 0, y = 0;

    if (ncont <= 0) return 1;
    ends = (int *)calloc((size_t)ncont, sizeof(*ends));
    if (!ends) goto done;
    for (i = 0; i < ncont; i++) {
        unsigned v;
        if (face_u16(d, len, at, &v)) goto done;
        ends[i] = (int)v;
        at += 2;
        if (i == 0 && ends[0] < 0) goto done;
        if (i > 0 && ends[i] <= ends[i - 1]) goto done; /* not ascending: malformed */
    }
    points = ends[ncont - 1] + 1;
    if (points <= 0 || points > 0xffff) goto done;
    if (face_u16(d, len, at, &instruction_len)) goto done;
    at += 2;
    if ((size_t)instruction_len > len - at) goto done;
    at += instruction_len;

    flags = (unsigned char *)calloc((size_t)points, 1);
    xs = (double *)calloc((size_t)points, sizeof(*xs));
    ys = (double *)calloc((size_t)points, sizeof(*ys));
    on = (unsigned char *)calloc((size_t)points, 1);
    if (!flags || !xs || !ys || !on) goto done;

    for (i = 0; i < points;) {
        unsigned f;
        if (face_u8(d, len, at, &f)) goto done;
        at++;
        flags[i++] = (unsigned char)f;
        if (f & 0x08u) { /* repeat: the next byte says how many times */
            unsigned repeat;
            if (face_u8(d, len, at, &repeat)) goto done;
            at++;
            while (repeat-- && i < points) flags[i++] = (unsigned char)f;
        }
    }
    for (i = 0; i < points; i++) on[i] = (flags[i] & 0x01u) ? 1 : 0;

    for (i = 0; i < points; i++) {
        unsigned f = flags[i];
        if (f & 0x02u) { /* x is one byte */
            unsigned v;
            if (face_u8(d, len, at, &v)) goto done;
            at++;
            x += (f & 0x10u) ? (int)v : -(int)v;
        } else if (!(f & 0x10u)) { /* otherwise, unless "same", two bytes */
            int v;
            if (face_s16(d, len, at, &v)) goto done;
            at += 2;
            x += v;
        }
        xs[i] = (double)x;
    }
    for (i = 0; i < points; i++) {
        unsigned f = flags[i];
        if (f & 0x04u) {
            unsigned v;
            if (face_u8(d, len, at, &v)) goto done;
            at++;
            y += (f & 0x20u) ? (int)v : -(int)v;
        } else if (!(f & 0x20u)) {
            int v;
            if (face_s16(d, len, at, &v)) goto done;
            at += 2;
            y += v;
        }
        ys[i] = (double)y;
    }

    {
        int start = 0;
        for (i = 0; i < ncont; i++) {
            face_emit_contour(path, xs, ys, on, start, ends[i]);
            start = ends[i] + 1;
        }
    }
    rc = 0;

done:
    free(ends);
    free(flags);
    free(xs);
    free(ys);
    free(on);
    return rc;
}

/* Applies a 2x2 matrix and a translation to the commands a component appended.
 * Component offsets are in the same units as everything else here, so no
 * scaling by units per em happens until the rasterizer. */
static void face_transform(yamd_path *path, int from, double xx, double xy, double yx,
                           double yy, double dx, double dy) {
    int i;
    for (i = from; i < path->count; i++) {
        yamd_path_command *c = &path->items[i];
        double x1 = c->x1 * xx + c->y1 * yx + dx;
        double y1 = c->x1 * xy + c->y1 * yy + dy;
        double cx = c->cx * xx + c->cy * yx + dx;
        double cy = c->cx * xy + c->cy * yy + dy;
        c->x1 = x1;
        c->y1 = y1;
        c->cx = cx;
        c->cy = cy;
    }
}

static int face_composite_outline(const yamd_face *face, size_t begin, yamd_path *path, int depth) {
    const unsigned char *d = face->data;
    size_t len = face->len;
    size_t at = begin + 10;

    for (;;) {
        unsigned flags, component;
        double dx = 0.0, dy = 0.0;
        double xx = 1.0, xy = 0.0, yx = 0.0, yy = 1.0;
        int from;
        int rc;

        if (face_u16(d, len, at, &flags)) return -1;
        at += 2;
        if (face_u16(d, len, at, &component)) return -1;
        at += 2;
        if (flags & 0x0001u) { /* word args */
            int a, b;
            if (face_s16(d, len, at, &a)) return -1;
            if (face_s16(d, len, at + 2, &b)) return -1;
            at += 4;
            dx = (double)a;
            dy = (double)b;
        } else {
            unsigned a, b;
            int ai, bi;
            if (face_u8(d, len, at, &a)) return -1;
            if (face_u8(d, len, at + 1, &b)) return -1;
            at += 2;
            ai = (a & 0x80u) ? (int)a - 0x100 : (int)a;
            bi = (b & 0x80u) ? (int)b - 0x100 : (int)b;
            dx = (double)ai;
            dy = (double)bi;
        }
        if (!(flags & 0x0002u)) {
            /* The args are point indices, not offsets: aligning a point of this
             * component with one of the composite. That needs the already
             * assembled outline and is rare - report "no outline" instead of
             * silently drawing the component at the origin. */
            return 1;
        }
        if (flags & 0x0008u) {
            int s;
            if (face_s16(d, len, at, &s)) return -1;
            at += 2;
            xx = yy = (double)s / 16384.0;
        } else if (flags & 0x0040u) {
            int a, b;
            if (face_s16(d, len, at, &a)) return -1;
            if (face_s16(d, len, at + 2, &b)) return -1;
            at += 4;
            xx = (double)a / 16384.0;
            yy = (double)b / 16384.0;
        } else if (flags & 0x0080u) {
            int a, b, c, e;
            if (face_s16(d, len, at, &a)) return -1;
            if (face_s16(d, len, at + 2, &b)) return -1;
            if (face_s16(d, len, at + 4, &c)) return -1;
            if (face_s16(d, len, at + 6, &e)) return -1;
            at += 8;
            xx = (double)a / 16384.0;
            xy = (double)b / 16384.0;
            yx = (double)c / 16384.0;
            yy = (double)e / 16384.0;
        }
        from = path->count;
        rc = face_outline_depth(face, component, path, depth + 1);
        if (rc < 0) return rc;
        if (rc == 1) {
            /* A component with no outline contributes nothing, so the matrix
             * has to be dropped along with it or it would move the previous
             * component's points. */
            path->count = from;
        } else {
            face_transform(path, from, xx, xy, yx, yy, dx, dy);
        }
        if (!(flags & 0x0020u)) break; /* MORE_COMPONENTS */
    }
    return path->count ? 0 : 1;
}

static int face_outline_depth(const yamd_face *face, uint32_t gid, yamd_path *path, int depth) {
    const unsigned char *d = face->data;
    size_t len = face->len;
    size_t begin;
    size_t end;
    int ncont;
    size_t before;

    if (!face || !path) return -1;
    if (!face->has_glyf) return 1;
    if (gid >= (uint32_t)face->glyph_count) return 1;
    if (depth > 8) return -1; /* a component cycle is a broken font */
    begin = face_loca(face, gid);
    end = face_loca(face, gid + 1);
    if (end <= begin) return 1; /* empty glyph: a space has no outline */
    if (begin >= face->glyf_len || end > face->glyf_len) return -1;
    if (face_s16(d, len, face->glyf_off + begin, &ncont)) return -1;
    before = (size_t)path->count;
    if (ncont >= 0) {
        if (face_simple_outline(face, face->glyf_off + begin, path, ncont) != 0) {
            path->count = (int)before;
            return -1;
        }
    } else {
        int rc = face_composite_outline(face, face->glyf_off + begin, path, depth);
        if (rc < 0) {
            path->count = (int)before;
            return -1;
        }
        if (rc == 1) {
            path->count = (int)before;
            return 1;
        }
    }
    return (size_t)path->count > before ? 0 : 1;
}

/* ---------- load ---------- */

static void face_unmap_view(void *view, size_t len) {
    if (!view) return;
#if defined(_WIN32)
    (void)len;
    UnmapViewOfFile(view);
#else
    munmap(view, len);
#endif
}

static void face_clear(yamd_face *face) {
    if (!face) return;
    if (face->mapped)
        face_unmap_view(face->data, face->len);
    else
        free(face->data);
    free(face->standalone);
    free(face->tables);
    free(face->family);
    free(face);
}

void yamd_face_free(yamd_face *face) { if (!face) return; if (--face->refs <= 0) face_clear(face); }

static void face_put_u32(unsigned char *d, uint32_t v);
static void face_wr32(unsigned char *d, size_t len, size_t off, uint32_t v);

/* PDF's FontFile2 embedder and subsetter read a standalone sfnt (directory
 * offsets relative to byte 0, never a `ttcf` header). Mapped faces keep table
 * offsets as absolute file offsets for direct on-demand rasterization, so
 * materialize the standalone sfnt once on demand. */
static int face_build_standalone(yamd_face *face) {
    size_t total, at, i, nt;
    unsigned char *dst;
    if (!face || !face->data || face->table_count <= 0 || face->table_count > 4096)
        return -1;
    if (face->dir_off > face->len || face->len - face->dir_off < 12)
        return -1;
    nt = (size_t)face->table_count;
    total = 12u + nt * 16u;
    for (i = 0; i < nt; i++) {
        size_t n = face->tables[i].length;
        /* Skip directory records whose range falls outside the file. */
        if (face->tables[i].offset > face->len || n > face->len - face->tables[i].offset)
            continue;
        if (n > (size_t)256u * 1024u * 1024u - total)
            return -1;
        total += (n + 3u) & ~(size_t)3u;
    }
    dst = (unsigned char *)calloc(total, 1);
    if (!dst) return -1;
    memcpy(dst, face->data + face->dir_off, 12);
    at = 12u + nt * 16u;
    for (i = 0; i < nt; i++) {
        size_t rec = 12u + i * 16u;
        size_t n = face->tables[i].length;
        if (face->tables[i].offset > face->len || n > face->len - face->tables[i].offset) {
            face_wr32(dst, total, rec + 8, 0);
            face_wr32(dst, total, rec + 12, 0);
            continue;
        }
        face_wr32(dst, total, rec, face->tables[i].tag);
        face_wr32(dst, total, rec + 4, face->tables[i].checksum);
        face_wr32(dst, total, rec + 8, (uint32_t)at);
        face_wr32(dst, total, rec + 12, (uint32_t)n);
        if (n && at <= total && n <= total - at)
            memcpy(dst + at, face->data + face->tables[i].offset, n);
        at += (n + 3u) & ~(size_t)3u;
    }
    free(face->standalone);
    face->standalone = dst;
    face->standalone_len = total;
    return 0;
}

const unsigned char *yamd_face_bytes(const yamd_face *face) {
    yamd_face *mut = (yamd_face *)face;
    if (!face) return NULL;
    if (!face->mapped) return face->data;
    if (!face->standalone && face_build_standalone(mut) != 0) return NULL;
    return face->standalone;
}

size_t yamd_face_bytes_len(const yamd_face *face) {
    if (!face) return 0;
    if (!face->mapped) return face->len;
    if (!face->standalone && face_build_standalone((yamd_face *)face) != 0) return 0;
    return face->standalone_len;
}

static int face_require(yamd_face *face, uint32_t tag, const face_table **out) {
    const face_table *t = face_find(face, tag);
    if (!t) {
        if (out) *out = NULL;
        return -1;
    }
    if (t->offset > face->len || t->length > face->len - t->offset) {
        if (out) *out = NULL;
        return -2;
    }
    if (out) *out = t;
    return 0;
}

/* A TrueType collection (`.ttc`, `ttcf` header) holds several faces sharing
 * tables; the view font is one of them (Microsoft YaHei on Windows ships only
 * as a collection). The first face is copied out into a standalone sfnt:
 * table data is relocated and every directory offset is rewritten relative to
 * the new file, so the rest of the loader, the PDF FontFile2 embedder and the
 * borrowing APIs never see a collection. */
static void face_put_u32(unsigned char *d, uint32_t v) {
    d[0] = (unsigned char)(v >> 24);
    d[1] = (unsigned char)(v >> 16);
    d[2] = (unsigned char)(v >> 8);
    d[3] = (unsigned char)v;
}

static void face_wr32(unsigned char *d, size_t len, size_t off, uint32_t v) {
    if (!d || off > len || len - off < 4) return;
    d[off] = (unsigned char)(v >> 24);
    d[off + 1] = (unsigned char)(v >> 16);
    d[off + 2] = (unsigned char)(v >> 8);
    d[off + 3] = (unsigned char)v;
}

static int face_from_ttc(const unsigned char *src, size_t len, unsigned char **out,
                         size_t *out_len, yamd_face_status *why) {
    uint32_t version = 0, num_fonts = 0, base = 0;
    unsigned num_tables = 0;
    size_t dir, total, at, i;

    *out = NULL;
    *out_len = 0;
    if (len < 12) { *why = YAMD_FACE_TOO_SHORT; return -1; }
    if (face_u32(src, len, 4, &version) || (version != 0x00010000u && version != 0x00020000u)) {
        *why = YAMD_FACE_NOT_SFNT;
        return -1;
    }
    if (face_u32(src, len, 8, &num_fonts) || num_fonts == 0 || num_fonts > 1024u) {
        *why = YAMD_FACE_NOT_SFNT;
        return -1;
    }
    if ((size_t)num_fonts * 4u + 12u > len) { *why = YAMD_FACE_TOO_SHORT; return -1; }
    if (face_u32(src, len, 12, &base) || (size_t)base > len || len - (size_t)base < 12) {
        *why = YAMD_FACE_NOT_SFNT;
        return -1;
    }
    if (face_u16(src, len, (size_t)base + 4, &num_tables) || num_tables == 0 ||
        num_tables > 4096u) {
        *why = YAMD_FACE_NOT_SFNT;
        return -1;
    }
    dir = (size_t)base + 12u;
    if (dir > len || (size_t)num_tables * 16u > len - dir) {
        *why = YAMD_FACE_TOO_SHORT;
        return -1;
    }
    total = 12u + (size_t)num_tables * 16u;
    for (i = 0; i < num_tables; i++) {
        uint32_t off = 0, n = 0;
        size_t rec = dir + i * 16u;
        if (face_u32(src, len, rec + 8, &off) || face_u32(src, len, rec + 12, &n) ||
            (size_t)off > len || (size_t)n > len - (size_t)off) {
            *why = YAMD_FACE_TABLE_TRUNCATED;
            return -1;
        }
        if ((size_t)n > (size_t)256u * 1024u * 1024u - (total < (size_t)256u * 1024u * 1024u ? total : 0)) {
            *why = YAMD_FACE_TABLE_TRUNCATED;
            return -1;
        }
        total += ((size_t)n + 3u) & ~(size_t)3u;
    }
    {
        unsigned char *dst = (unsigned char *)calloc(total ? total : 1u, 1);
        uint32_t sfnt_version = 0;
        if (!dst) { *why = YAMD_FACE_OUT_OF_MEMORY; return -1; }
        face_u32(src, len, (size_t)base, &sfnt_version);
        face_put_u32(dst, sfnt_version);
        memcpy(dst + 4, src + (size_t)base + 4, 8);
        at = 12u + (size_t)num_tables * 16u;
        for (i = 0; i < num_tables; i++) {
            size_t rec = dir + i * 16u;
            size_t out_rec = 12u + i * 16u;
            uint32_t off = 0, n = 0;
            face_u32(src, len, rec + 8, &off);
            face_u32(src, len, rec + 12, &n);
            memcpy(dst + out_rec, src + rec, 8);
            face_put_u32(dst + out_rec + 8, (uint32_t)at);
            face_put_u32(dst + out_rec + 12, n);
            if (n) memcpy(dst + at, src + off, n);
            at += ((size_t)n + 3u) & ~(size_t)3u;
        }
        *out = dst;
        *out_len = total;
    }
    *why = YAMD_FACE_OK;
    return 0;
}

/* `mapped != 0` borrows a read-only OS file mapping of size `len` whose first
 * font directory sits at `dir_off` (0 for TTF/OTF, first face for TTC). Table
 * offsets in both cases are absolute from the start of `bytes`, so glyph and
 * cmap lookups read straight out of demand-paged file pages without copying
 * a 15-20 MB CJK font into private heap memory. */
static int face_load_view(const unsigned char *bytes, size_t len, size_t dir_off,
                          int mapped, yamd_face **out, yamd_face_status *status) {
    yamd_face *face;
    const face_table *t;
    const unsigned char *dir;
    size_t dir_len;
    uint32_t version;
    unsigned num_tables = 0;
    unsigned i;
    yamd_face_status local = YAMD_FACE_OK;

    if (out) *out = NULL;
    if (!out) return -1;

    face = (yamd_face *)calloc(1, sizeof(*face));
    if (face) face->refs = 1;
    if (!face) {
        if (status) *status = YAMD_FACE_OUT_OF_MEMORY;
        return -1;
    }
    face->family = NULL;
    if (mapped) {
        face->data = (unsigned char *)bytes;
        face->len = len;
        face->mapped = 1;
        face->dir_off = dir_off;
    }
    if (!bytes || len < 12 || dir_off > len - 12) {
        local = YAMD_FACE_TOO_SHORT;
        goto fail;
    }
    if (mapped) {
        dir = bytes + dir_off;
        dir_len = len - dir_off;
    } else if (len >= 4 && face_tag(bytes, 0) == FACE_TAG('t', 't', 'c', 'f')) {
        unsigned char *single = NULL;
        size_t single_len = 0;
        if (face_from_ttc(bytes, len, &single, &single_len, &local) != 0)
            goto fail;
        face->data = single;
        face->len = single_len;
        face->dir_off = 0;
        dir = single;
        dir_len = single_len;
    } else {
        face->data = (unsigned char *)malloc(len);
        if (!face->data) {
            local = YAMD_FACE_OUT_OF_MEMORY;
            goto fail;
        }
        memcpy(face->data, bytes, len);
        face->len = len;
        face->dir_off = 0;
        dir = face->data;
        dir_len = len;
    }

    version = face_tag(dir, 0);
    if (version != 0x00010000u && version != FACE_TAG('t', 'r', 'u', 'e') &&
        version != FACE_TAG('O', 'T', 'T', 'O')) {
        local = YAMD_FACE_NOT_SFNT;
        goto fail;
    }
    if (face_u16(dir, dir_len, 4, &num_tables)) {
        local = YAMD_FACE_TOO_SHORT;
        goto fail;
    }
    if (num_tables == 0 || num_tables > 4096u) {
        local = YAMD_FACE_NOT_SFNT;
        goto fail;
    }
    if ((size_t)num_tables * 16 + 12 > dir_len) {
        local = YAMD_FACE_TOO_SHORT;
        goto fail;
    }
    face->tables = (face_table *)calloc(num_tables, sizeof(*face->tables));
    if (!face->tables) {
        local = YAMD_FACE_OUT_OF_MEMORY;
        goto fail;
    }
    face->table_count = (int)num_tables;
    for (i = 0; i < num_tables; i++) {
        size_t rec = 12 + (size_t)i * 16;
        uint32_t offset, length, checksum = 0;
        face->tables[i].tag = face_tag(dir, rec);
        if (face_u32(dir, dir_len, rec + 4, &checksum) ||
            face_u32(dir, dir_len, rec + 8, &offset) ||
            face_u32(dir, dir_len, rec + 12, &length)) {
            local = YAMD_FACE_TOO_SHORT;
            goto fail;
        }
        face->tables[i].checksum = checksum;
        face->tables[i].offset = (size_t)offset;
        face->tables[i].length = (size_t)length;
    }

    if (face_require(face, FACE_TAG('h', 'e', 'a', 'd'), &t) == 0) {
        unsigned upem;
        int loc_format;
        if (face_u16(face->data, face->len, t->offset + 18, &upem) ||
            face_s16(face->data, face->len, t->offset + 50, &loc_format)) {
            local = YAMD_FACE_TABLE_TRUNCATED;
            goto fail;
        }
        /* A zero em square would make every division here infinite. */
        face->units_per_em = (int)upem;
        if (face->units_per_em <= 0) face->units_per_em = 1000;
        face->index_to_loc_format = loc_format;
    } else {
        local = YAMD_FACE_NO_TABLE;
        goto fail;
    }
    if (face_require(face, FACE_TAG('h', 'h', 'e', 'a'), &t) == 0) {
        int asc, desc, gap, nmetrics;
        if (face_s16(face->data, face->len, t->offset + 4, &asc) ||
            face_s16(face->data, face->len, t->offset + 6, &desc) ||
            face_s16(face->data, face->len, t->offset + 8, &gap)) {
            local = YAMD_FACE_TABLE_TRUNCATED;
            goto fail;
        }
        /* numberOfHMetrics is the last field; a table one field short still
         * carries usable vertical metrics, so its absence is not fatal. */
        nmetrics = 0;
        {
            unsigned v;
            if (face_u16(face->data, face->len, t->offset + 34, &v) == 0) nmetrics = (int)v;
        }
        face->ascent = asc;
        face->descent = desc < 0 ? -desc : desc;
        face->line_gap = gap;
        face->hmetric_count = nmetrics;
    } else {
        local = YAMD_FACE_NO_TABLE;
        goto fail;
    }
    if (face_require(face, FACE_TAG('m', 'a', 'x', 'p'), &t) == 0) {
        unsigned ng;
        if (face_u16(face->data, face->len, t->offset + 4, &ng)) {
            local = YAMD_FACE_TABLE_TRUNCATED;
            goto fail;
        }
        face->glyph_count = (int)ng;
    } else {
        local = YAMD_FACE_NO_TABLE;
        goto fail;
    }
    if (face_require(face, FACE_TAG('h', 'm', 't', 'x'), &t) == 0) {
        face->hmtx_off = t->offset;
        if (face->hmetric_count <= 0) {
            /* hhea's count is authoritative for the layout of hmtx; when it is
             * missing, one metrics pair per glyph is the only reading that
             * cannot invent data. */
            face->hmetric_count = face->glyph_count;
        }
        if (face->hmetric_count > face->glyph_count) face->hmetric_count = face->glyph_count;
    } else {
        local = YAMD_FACE_NO_TABLE;
        goto fail;
    }
    if (face_require(face, FACE_TAG('c', 'm', 'a', 'p'), &t) == 0) {
        if (face_pick_cmap(face, t->offset, t->length)) {
            local = YAMD_FACE_NO_TABLE;
            goto fail;
        }
    } else {
        local = YAMD_FACE_NO_TABLE;
        goto fail;
    }
    if (face_require(face, FACE_TAG('n', 'a', 'm', 'e'), &t) == 0) {
        if (face_read_family(face, t->offset, t->length)) {
            local = YAMD_FACE_OUT_OF_MEMORY;
            goto fail;
        }
    }
    if (!face->family) {
        face->family = (char *)calloc(1, 1);
        if (!face->family) {
            local = YAMD_FACE_OUT_OF_MEMORY;
            goto fail;
        }
    }
    /* Outlines are optional: an OpenType face with CFF outlines has metrics and
     * a cmap but no `glyf`, and reporting that is more useful than refusing it. */
    if (face_require(face, FACE_TAG('g', 'l', 'y', 'f'), &t) == 0) {
        face->glyf_off = t->offset;
        face->glyf_len = t->length;
        if (face_require(face, FACE_TAG('l', 'o', 'c', 'a'), &t) == 0) {
            face->loca_off = t->offset;
            face->loca_len = t->length;
            face->has_glyf = 1;
        }
    }

    if (status) *status = YAMD_FACE_OK;
    *out = face;
    return 0;

fail:
    face_clear(face);
    if (status) *status = local;
    return -1;
}

int yamd_face_load_memory(const void *bytes, size_t len, yamd_face **out,
                          yamd_face_status *status) {
    return face_load_view(bytes, len, 0, 0, out, status);
}

static void *face_map_file(const char *path, size_t *size_out) {
    *size_out = 0;
#if defined(_WIN32)
    wchar_t *wp = NULL;
    HANDLE h = INVALID_HANDLE_VALUE, hm = NULL;
    LARGE_INTEGER fsz;
    void *view = NULL;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    UINT cp = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (n <= 0) { cp = CP_ACP; flags = 0; n = MultiByteToWideChar(cp, flags, path, -1, NULL, 0); }
    if (n <= 0) return NULL;
    wp = (wchar_t *)malloc((size_t)n * sizeof *wp);
    if (!wp) return NULL;
    if (MultiByteToWideChar(cp, flags, path, -1, wp, n) != n) { free(wp); return NULL; }
    h = CreateFileW(wp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wp);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    if (!GetFileSizeEx(h, &fsz) || fsz.QuadPart <= 0 || (unsigned long long)fsz.QuadPart > (unsigned long long)SIZE_MAX) {
        CloseHandle(h);
        return NULL;
    }
    hm = CreateFileMappingW(h, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!hm) { CloseHandle(h); return NULL; }
    view = MapViewOfFile(hm, FILE_MAP_READ, 0, 0, 0);
    /* The mapped view stays valid after both handles are closed. */
    CloseHandle(hm);
    CloseHandle(h);
    if (!view) return NULL;
    *size_out = (size_t)fsz.QuadPart;
    return view;
#else
    int fd = open(path, O_RDONLY);
    struct stat st;
    void *view;
    if (fd < 0) return NULL;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) { close(fd); return NULL; }
    view = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (view == MAP_FAILED) return NULL;
    *size_out = (size_t)st.st_size;
    return view;
#endif
}

static int face_load_file_uncached(const char *path, yamd_face **out, yamd_face_status *status) {
    FILE *f;
    unsigned char *buf = NULL;
    long size;
    size_t got, msize = 0, dir_off = 0;
    int rc;
    void *mview;

    if (out) *out = NULL;
    if (!path || !out) return -1;

    mview = face_map_file(path, &msize);
    if (mview) {
        const unsigned char *mv = (const unsigned char *)mview;
        if (msize >= 12 && face_tag(mv, 0) == FACE_TAG('t', 't', 'c', 'f')) {
            uint32_t base = 0;
            if (face_u32(mv, msize, 12, &base) == 0 && (size_t)base <= msize - 12)
                dir_off = (size_t)base;
            else
                dir_off = SIZE_MAX;  /* invalid TTC header: fail validation */
        }
        return face_load_view(mv, msize, dir_off, 1, out, status);
    }

    f = yamd_path_fopen(path, "rb");
    if (!f) {
        if (status) *status = YAMD_FACE_TOO_SHORT;
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        if (status) *status = YAMD_FACE_TOO_SHORT;
        return -1;
    }
    size = ftell(f);
    if (size <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        if (status) *status = YAMD_FACE_TOO_SHORT;
        return -1;
    }
    buf = (unsigned char *)malloc((size_t)size);
    if (!buf) {
        fclose(f);
        if (status) *status = YAMD_FACE_OUT_OF_MEMORY;
        return -1;
    }
    got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    rc = yamd_face_load_memory(buf, got, out, status);
    free(buf);
    return rc;

}


/* Immutable faces are shared between font chains (each chain drops its own
 * reference through yamd_face_free). An 8-slot LRU keeps the default primary,
 * fallback and emoji faces warm across document opens and export jobs. */
#define FACE_FILE_CACHE_SLOTS 8
typedef struct face_cache_entry {
    char path[1024];
    yamd_face *face;    /* cache owns one reference */
    unsigned long long used;
} face_cache_entry;

static face_cache_entry g_face_cache[FACE_FILE_CACHE_SLOTS];
static unsigned long long g_face_cache_tick = 0;

#if defined(_WIN32)
static CRITICAL_SECTION g_face_cache_lock;
static INIT_ONCE g_face_cache_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK face_cache_init_once(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    InitializeCriticalSection(&g_face_cache_lock);
    return TRUE;
}
static void face_cache_lock(void) {
    InitOnceExecuteOnce(&g_face_cache_once, face_cache_init_once, NULL, NULL);
    EnterCriticalSection(&g_face_cache_lock);
}
static void face_cache_unlock(void) { LeaveCriticalSection(&g_face_cache_lock); }
#else
static pthread_mutex_t g_face_cache_lock = PTHREAD_MUTEX_INITIALIZER;
static void face_cache_lock(void) { pthread_mutex_lock(&g_face_cache_lock); }
static void face_cache_unlock(void) { pthread_mutex_unlock(&g_face_cache_lock); }
#endif

int yamd_face_load_file(const char *path, yamd_face **out, yamd_face_status *status) {
    yamd_face *loaded = NULL;
    int i, best = 0;
    int rc;

    if (!out) return -1;
    if (!path) return face_load_file_uncached(path, out, status);

    face_cache_lock();
    for (i = 0; i < FACE_FILE_CACHE_SLOTS; i++) {
        if (g_face_cache[i].face && strcmp(g_face_cache[i].path, path) == 0) {
            g_face_cache[i].face->refs++;
            g_face_cache[i].used = ++g_face_cache_tick;
            *out = g_face_cache[i].face;
            face_cache_unlock();
            if (status) *status = YAMD_FACE_OK;
            return 0;
        }
    }
    face_cache_unlock();

    rc = face_load_file_uncached(path, &loaded, status);
    if (rc != 0 || !loaded) return rc;

    face_cache_lock();
    /* Another thread may have loaded and cached the same file meanwhile. */
    for (i = 0; i < FACE_FILE_CACHE_SLOTS; i++) {
        if (g_face_cache[i].face && strcmp(g_face_cache[i].path, path) == 0) {
            yamd_face *cached = g_face_cache[i].face;
            cached->refs++;
            g_face_cache[i].used = ++g_face_cache_tick;
            face_cache_unlock();
            yamd_face_free(loaded);
            *out = cached;
            if (status) *status = YAMD_FACE_OK;
            return 0;
        }
    }
    best = -1;
    for (i = 0; i < FACE_FILE_CACHE_SLOTS; i++) {
        if (!g_face_cache[i].face) { best = i; break; }
        if (best < 0 || g_face_cache[i].used < g_face_cache[best].used) best = i;
    }
    if (g_face_cache[best].face) yamd_face_free(g_face_cache[best].face);
    loaded->refs++;     /* one reference for the caller, one for the cache */
    g_face_cache[best].face = loaded;
    g_face_cache[best].used = ++g_face_cache_tick;
    snprintf(g_face_cache[best].path, sizeof g_face_cache[best].path, "%s", path);
    face_cache_unlock();

    *out = loaded;
    return 0;
}

/* Extract one `name` record into `out` as UTF-8. Returns 1 when a record was
 * found, 0 otherwise. The scoring mirrors face_read_family(): Windows English
 * first, then other Windows locales, then Unicode, then Macintosh. */
static int face_extract_name(const unsigned char *data, size_t len, size_t name_off,
                             size_t name_len, unsigned wanted, char *out, size_t out_cap) {
    unsigned count = 0, string_off = 0, i;
    size_t best = 0;
    unsigned best_len = 0, best_score = 0, best_platform = 3;

    if (!out || out_cap == 0) return 0;
    out[0] = '\0';
    if (face_u16(data, len, name_off + 2, &count)) return 0;
    if (face_u16(data, len, name_off + 4, &string_off)) return 0;
    for (i = 0; i < count; i++) {
        size_t rec = name_off + 6 + (size_t)i * 12;
        unsigned platform, language, name_id, length, offset, score;
        if (face_u16(data, len, rec + 0, &platform)) break;
        if (face_u16(data, len, rec + 4, &language)) break;
        if (face_u16(data, len, rec + 6, &name_id)) break;
        if (face_u16(data, len, rec + 8, &length)) break;
        if (face_u16(data, len, rec + 10, &offset)) break;
        if (name_id != wanted) continue;
        score = platform == 3 ? (language == 0x409 ? 3u : 2u) : (platform == 0 ? 2u : 1u);
        if (score <= best_score) continue;
        if (string_off > name_len) continue;
        if ((size_t)offset > name_len - string_off) continue;
        if ((size_t)length > name_len - string_off - (size_t)offset) continue;
        best = name_off + string_off + offset;
        best_len = length;
        best_score = score;
        best_platform = platform;
    }
    if (!best_score) return 0;
    if (best_platform == 1)
        face_latin1_to_utf8(data, len, best, best_len, out, out_cap);
    else
        face_utf16be_to_utf8(data, len, best, best_len, out, out_cap);
    return out[0] != '\0';
}

static int face_probe_read(FILE *f, uint32_t off, void *buf, size_t n) {
    if (off > 0x7fffffffUL) return -1;
    if (fseek(f, (long)off, SEEK_SET) != 0) return -1;
    return fread(buf, 1, n, f) == n ? 0 : -1;
}

int yamd_face_probe_file(const char *path, char *family, size_t family_cap, char *style,
                         size_t style_cap, int *has_outlines) {
    FILE *f;
    unsigned char hdr[12], rec[16];
    unsigned char *namebuf = NULL;
    unsigned num_tables, i;
    uint32_t base = 0, name_off = 0, name_len = 0, table_off, table_len;
    unsigned have_head = 0, have_hhea = 0, have_maxp = 0, have_hmtx = 0, have_cmap = 0;
    unsigned have_glyf = 0, have_loca = 0;
    long size;
    int rc = -1;

    if (family && family_cap) family[0] = '\0';
    if (style && style_cap) style[0] = '\0';
    if (has_outlines) *has_outlines = 0;
    if (!path) return -1;
    f = yamd_path_fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 12 || fseek(f, 0, SEEK_SET) != 0)
        goto done;
    if (fread(hdr, 1, 12, f) != 12) goto done;
    if (memcmp(hdr, "ttcf", 4) == 0) {
        uint32_t nfonts = 0;
        if (face_u32(hdr, 12, 8, &nfonts) || nfonts == 0) goto done;
        if (face_probe_read(f, 12, rec, 4)) goto done;
        if (face_u32(rec, 4, 0, &base)) goto done;
        if ((uint64_t)base > (uint64_t)(size - 12)) goto done;
        if (face_probe_read(f, base, hdr, 12)) goto done;
    }
    {
        uint32_t version;
        if (face_u32(hdr, 12, 0, &version)) goto done;
        if (version != 0x00010000u && version != FACE_TAG('t', 'r', 'u', 'e') &&
            version != FACE_TAG('O', 'T', 'T', 'O'))
            goto done;
        if (face_u16(hdr, 12, 4, &num_tables) || num_tables == 0 || num_tables > 4096u)
            goto done;
        if ((uint64_t)base + 12u + (uint64_t)num_tables * 16u > (uint64_t)size) goto done;
        for (i = 0; i < num_tables; i++) {
            uint32_t tag;
            if (face_probe_read(f, base + 12u + i * 16u, rec, 16)) goto done;
            tag = face_tag(rec, 0);
            if (face_u32(rec, 16, 8, &table_off) || face_u32(rec, 16, 12, &table_len)) goto done;
            if ((uint64_t)table_off + table_len > (uint64_t)size) continue;
            if (tag == FACE_TAG('n', 'a', 'm', 'e')) {
                name_off = table_off;
                name_len = table_len;
            } else if (tag == FACE_TAG('h', 'e', 'a', 'd')) {
                have_head = 1;
            } else if (tag == FACE_TAG('h', 'h', 'e', 'a')) {
                have_hhea = 1;
            } else if (tag == FACE_TAG('m', 'a', 'x', 'p')) {
                have_maxp = 1;
            } else if (tag == FACE_TAG('h', 'm', 't', 'x')) {
                have_hmtx = 1;
            } else if (tag == FACE_TAG('c', 'm', 'a', 'p')) {
                have_cmap = 1;
            } else if (tag == FACE_TAG('g', 'l', 'y', 'f')) {
                have_glyf = 1;
            } else if (tag == FACE_TAG('l', 'o', 'c', 'a')) {
                have_loca = 1;
            }
        }
    }
    if (!have_head || !have_hhea || !have_maxp || !have_hmtx || !have_cmap) goto done;
    if (!name_off || name_len < 6 || name_len > 4u * 1024u * 1024u) goto done;
    namebuf = (unsigned char *)malloc(name_len);
    if (!namebuf) goto done;
    if (face_probe_read(f, name_off, namebuf, name_len)) goto done;
    if (family && family_cap) {
        if (!face_extract_name(namebuf, name_len, 0, name_len, 1, family, family_cap))
            (void)face_extract_name(namebuf, name_len, 0, name_len, 16, family, family_cap);
    }
    if (style && style_cap) {
        if (!face_extract_name(namebuf, name_len, 0, name_len, 2, style, style_cap))
            (void)face_extract_name(namebuf, name_len, 0, name_len, 17, style, style_cap);
    }
    if (has_outlines) *has_outlines = (have_glyf && have_loca) ? 1 : 0;
    rc = 0;
done:
    free(namebuf);
    fclose(f);
    return rc;
}

int yamd_face_units_per_em(const yamd_face *face) { return face ? face->units_per_em : 0; }
int yamd_face_ascent(const yamd_face *face) { return face ? face->ascent : 0; }
int yamd_face_descent(const yamd_face *face) { return face ? face->descent : 0; }
int yamd_face_line_gap(const yamd_face *face) { return face ? face->line_gap : 0; }
int yamd_face_glyph_count(const yamd_face *face) { return face ? face->glyph_count : 0; }
int yamd_face_has_outlines(const yamd_face *face) { return face ? face->has_glyf : 0; }

const char *yamd_face_family(const yamd_face *face) {
    return (face && face->family) ? face->family : "";
}

static unsigned face_lower(unsigned c) {
    return (c >= 'A' && c <= 'Z') ? c + 32u : c;
}

int yamd_face_family_is(const yamd_face *face, const char *name) {
    const char *a = yamd_face_family(face);
    const char *b = name ? name : "";
    for (;;) {
        unsigned ca, cb;
        /* Spaces and hyphens are separators in a family name and typographic
         * noise in a query: "Noto Sans" and "NotoSans" name the same family. */
        while (*a == ' ' || *a == '-' || *a == '_') a++;
        while (*b == ' ' || *b == '-' || *b == '_') b++;
        ca = face_lower((unsigned char)*a);
        cb = face_lower((unsigned char)*b);
        if (ca != cb) return 0;
        if (!ca) return 1;
        a++;
        b++;
    }
}

uint32_t yamd_face_glyph(const yamd_face *face, uint32_t cp) {
    uint32_t gid;
    if (!face) return 0;
    if (face->sub_format == 12) {
        gid = face_cmap12(face, cp);
    } else {
        gid = face_cmap4(face, cp);
    }
    if (gid >= (uint32_t)face->glyph_count) return 0;
    return gid;
}

int yamd_face_advance(const yamd_face *face, uint32_t gid) {
    unsigned v;
    int slot;
    if (!face || face->hmetric_count <= 0) return 0;
    slot = (int)gid;
    if (slot >= face->hmetric_count) slot = face->hmetric_count - 1;
    if (slot < 0) slot = 0;
    if (face_u16(face->data, face->len, face->hmtx_off + (size_t)slot * 4, &v)) return 0;
    return (int)v;
}

int yamd_face_lsb(const yamd_face *face, uint32_t gid) {
    int v;
    int slot;
    if (!face || face->hmetric_count <= 0) return 0;
    slot = (int)gid;
    if (slot >= face->hmetric_count) slot = face->hmetric_count - 1;
    if (slot < 0) slot = 0;
    if (face_s16(face->data, face->len, face->hmtx_off + (size_t)slot * 4 + 2, &v)) return 0;
    return v;
}

int yamd_face_glyph_bounds(const yamd_face *face, uint32_t gid, double *xmin, double *ymin,
                           double *xmax, double *ymax) {
    size_t begin, end;
    int a, b, c, e;
    if (xmin) *xmin = 0.0;
    if (ymin) *ymin = 0.0;
    if (xmax) *xmax = 0.0;
    if (ymax) *ymax = 0.0;
    if (!face || !face->has_glyf) return 1;
    if (gid >= (uint32_t)face->glyph_count) return 1;
    begin = face_loca(face, gid);
    end = face_loca(face, gid + 1);
    if (end <= begin || begin >= face->glyf_len || end > face->glyf_len) return 1;
    if (face_s16(face->data, face->len, face->glyf_off + begin + 2, &a)) return 1;
    if (face_s16(face->data, face->len, face->glyf_off + begin + 4, &b)) return 1;
    if (face_s16(face->data, face->len, face->glyf_off + begin + 6, &c)) return 1;
    if (face_s16(face->data, face->len, face->glyf_off + begin + 8, &e)) return 1;
    if (xmin) *xmin = (double)a;
    if (ymin) *ymin = (double)b;
    if (xmax) *xmax = (double)c;
    if (ymax) *ymax = (double)e;
    return 0;
}

int yamd_face_outline(const yamd_face *face, uint32_t gid, yamd_path *path) {
    if (!path) return -1;
    return face_outline_depth(face, gid, path, 0);
}
