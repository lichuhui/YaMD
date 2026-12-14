#include "font_fixture.h"

#include <stdlib.h>
#include <string.h>

const font_fixture_glyph font_fixture_latin_glyphs[] = {
    {0, 512, FONT_FIXTURE_EMPTY}, /* .notdef */
    {'A', 512, FONT_FIXTURE_BOX},
    {'B', 512, FONT_FIXTURE_HOLE},
    {'C', 512, FONT_FIXTURE_TRIANGLE},
    {'D', 256, FONT_FIXTURE_BOX},
};
const int font_fixture_latin_count =
    (int)(sizeof font_fixture_latin_glyphs / sizeof font_fixture_latin_glyphs[0]);

/* ---------- a byte buffer ---------- */

typedef struct buf {
    unsigned char *d;
    size_t n;
    size_t cap;
} buf;

static int buf_reserve(buf *b, size_t extra) {
    size_t need = b->n + extra;
    if (need <= b->cap) return 0;
    {
        size_t next = b->cap ? b->cap : 256;
        unsigned char *d;
        while (next < need) next *= 2;
        d = (unsigned char *)realloc(b->d, next);
        if (!d) return -1;
        b->d = d;
        b->cap = next;
    }
    return 0;
}

static int buf_bytes(buf *b, const void *src, size_t n) {
    if (buf_reserve(b, n)) return -1;
    memcpy(b->d + b->n, src, n);
    b->n += n;
    return 0;
}

static int buf_u8(buf *b, unsigned v) {
    unsigned char c = (unsigned char)v;
    return buf_bytes(b, &c, 1);
}

static int buf_u16(buf *b, unsigned v) {
    unsigned char c[2];
    c[0] = (unsigned char)(v >> 8);
    c[1] = (unsigned char)v;
    return buf_bytes(b, c, 2);
}

static int buf_s16(buf *b, int v) { return buf_u16(b, (unsigned)(v & 0xffff)); }

static int buf_u32(buf *b, uint32_t v) {
    unsigned char c[4];
    c[0] = (unsigned char)(v >> 24);
    c[1] = (unsigned char)(v >> 16);
    c[2] = (unsigned char)(v >> 8);
    c[3] = (unsigned char)v;
    return buf_bytes(b, c, 4);
}

/* Pads to a four-byte boundary: every table offset in a font is aligned, and a
 * parser is allowed to rely on it. */
static int buf_align4(buf *b) {
    while (b->n % 4) {
        if (buf_u8(b, 0)) return -1;
    }
    return 0;
}

static void buf_free(buf *b) {
    free(b->d);
    b->d = NULL;
    b->n = 0;
    b->cap = 0;
}

/* ---------- glyph shapes ---------- */

#define MAX_POINTS 8

typedef struct shape_points {
    int contours;
    int count;
    int end[MAX_POINTS];   /* last point index of each contour */
    int xs[MAX_POINTS];
    int ys[MAX_POINTS];
} shape_points;

static void shape_of(int shape, shape_points *out) {
    memset(out, 0, sizeof(*out));
    switch (shape) {
    case FONT_FIXTURE_BOX:
        out->contours = 1;
        out->count = 4;
        out->end[0] = 3;
        /* Clockwise, y up: bottom-left, bottom-right, top-right, top-left. */
        out->xs[0] = 128; out->ys[0] = 128;
        out->xs[1] = 896; out->ys[1] = 128;
        out->xs[2] = 896; out->ys[2] = 896;
        out->xs[3] = 128; out->ys[3] = 896;
        break;
    case FONT_FIXTURE_HOLE:
        out->contours = 2;
        out->count = 8;
        out->end[0] = 3;
        out->end[1] = 7;
        out->xs[0] = 128; out->ys[0] = 128;
        out->xs[1] = 896; out->ys[1] = 128;
        out->xs[2] = 896; out->ys[2] = 896;
        out->xs[3] = 128; out->ys[3] = 896;
        /* Counter-clockwise: the hole is the winding, not a second shape. */
        out->xs[4] = 384; out->ys[4] = 384;
        out->xs[5] = 384; out->ys[5] = 640;
        out->xs[6] = 640; out->ys[6] = 640;
        out->xs[7] = 640; out->ys[7] = 384;
        break;
    case FONT_FIXTURE_BOX_CCW:
        out->contours = 1;
        out->count = 4;
        out->end[0] = 3;
        out->xs[0] = 128; out->ys[0] = 896;
        out->xs[1] = 896; out->ys[1] = 896;
        out->xs[2] = 896; out->ys[2] = 128;
        out->xs[3] = 128; out->ys[3] = 128;
        break;
    case FONT_FIXTURE_TRIANGLE:
        out->contours = 1;
        out->count = 3;
        out->end[0] = 2;
        out->xs[0] = 128; out->ys[0] = 128;
        out->xs[1] = 896; out->ys[1] = 128;
        out->xs[2] = 512; out->ys[2] = 896;
        break;
    default:
        break;
    }
}

/* One glyph record. All points on-curve, coordinates as 16-bit deltas: the
 * fixture has no curves, because a curve's coverage depends on the flattening
 * tolerance and that is not what this test is about. */
static int glyph_write(buf *glyf, const font_fixture_glyph *g, int *xmin, int *ymin, int *xmax,
                       int *ymax) {
    shape_points s;
    int i;

    shape_of(g->shape, &s);
    if (s.count == 0) {
        *xmin = *ymin = *xmax = *ymax = 0;
        return 0; /* an empty glyph occupies no bytes at all */
    }
    *xmin = *xmax = s.xs[0];
    *ymin = *ymax = s.ys[0];
    for (i = 1; i < s.count; i++) {
        if (s.xs[i] < *xmin) *xmin = s.xs[i];
        if (s.xs[i] > *xmax) *xmax = s.xs[i];
        if (s.ys[i] < *ymin) *ymin = s.ys[i];
        if (s.ys[i] > *ymax) *ymax = s.ys[i];
    }

    if (buf_s16(glyf, s.contours)) return -1;
    if (buf_s16(glyf, *xmin) || buf_s16(glyf, *ymin)) return -1;
    if (buf_s16(glyf, *xmax) || buf_s16(glyf, *ymax)) return -1;
    for (i = 0; i < s.contours; i++) {
        if (buf_u16(glyf, (unsigned)s.end[i])) return -1;
    }
    if (buf_u16(glyf, 0)) return -1; /* instructionLength */
    for (i = 0; i < s.count; i++) {
        if (buf_u8(glyf, 0x01)) return -1; /* on-curve, both deltas are words */
    }
    for (i = 0; i < s.count; i++) {
        int prev = i ? s.xs[i - 1] : 0;
        if (buf_s16(glyf, s.xs[i] - prev)) return -1;
    }
    for (i = 0; i < s.count; i++) {
        int prev = i ? s.ys[i - 1] : 0;
        if (buf_s16(glyf, s.ys[i] - prev)) return -1;
    }
    return buf_align4(glyf);
}

/* ---------- cmap ---------- */

static unsigned log2_floor(unsigned v) {
    unsigned r = 0;
    while (v > 1) {
        v >>= 1;
        r++;
    }
    return r;
}

/* Code points in ascending order. Both cmap formats require it - a format 4
 * segment list is searched by end code, a format 12 group list by start code -
 * so a fixture that writes them in glyph order produces a font no reader can
 * look up. Sorted here, once, rather than asking each writer to remember. */
static int cmap_order(const font_fixture_glyph *glyphs, int count, int *order) {
    int n = 0;
    int i;
    int j;
    for (i = 0; i < count; i++) {
        if (!glyphs[i].cp) continue;
        order[n++] = i;
    }
    for (i = 1; i < n; i++) {
        int v = order[i];
        j = i - 1;
        while (j >= 0 && glyphs[order[j]].cp > glyphs[v].cp) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = v;
    }
    return n;
}

static int cmap4(buf *out, const font_fixture_glyph *glyphs, int count) {
    int segments = 0;
    int i;
    int order[16];
    int ordered;
    unsigned seg;

    ordered = cmap_order(glyphs, count, order);
    for (i = 0; i < ordered; i++) {
        if (glyphs[order[i]].cp < 0x10000u) segments++;
    }
    segments++; /* the mandatory 0xFFFF segment */
    seg = (unsigned)segments;

    if (buf_u16(out, 4)) return -1;
    if (buf_u16(out, 16u + 8u * seg)) return -1;
    if (buf_u16(out, 0)) return -1; /* language */
    if (buf_u16(out, seg * 2)) return -1;
    if (buf_u16(out, (unsigned)(2u << log2_floor(seg)))) return -1;
    if (buf_u16(out, log2_floor(seg))) return -1;
    if (buf_u16(out, seg * 2 - (unsigned)(2u << log2_floor(seg)))) return -1;

    for (i = 0; i < ordered; i++) {
        if (glyphs[order[i]].cp < 0x10000u) {
            if (buf_u16(out, glyphs[order[i]].cp)) return -1;
        }
    }
    if (buf_u16(out, 0xffff)) return -1;
    if (buf_u16(out, 0)) return -1; /* reservedPad */
    for (i = 0; i < ordered; i++) {
        if (glyphs[order[i]].cp < 0x10000u) {
            if (buf_u16(out, glyphs[order[i]].cp)) return -1;
        }
    }
    if (buf_u16(out, 0xffff)) return -1;
    for (i = 0; i < ordered; i++) {
        if (glyphs[order[i]].cp < 0x10000u) {
            /* idDelta maps the range to the glyph: (cp + delta) mod 65536. */
            int gid = order[i];
            if (buf_u16(out, (unsigned)(gid - (int)glyphs[gid].cp) & 0xffffu)) return -1;
        }
    }
    if (buf_u16(out, 1)) return -1; /* 0xFFFF + 1 wraps to glyph 0 */
    for (i = 0; i < segments; i++) {
        if (buf_u16(out, 0)) return -1; /* idRangeOffset: every range is delta-coded */
    }
    return 0;
}

static int cmap12(buf *out, const font_fixture_glyph *glyphs, int count) {
    uint32_t groups = 0;
    int order[16];
    int ordered;
    int i;

    ordered = cmap_order(glyphs, count, order);
    groups = (uint32_t)ordered;
    if (buf_u16(out, 12)) return -1;
    if (buf_u16(out, 0)) return -1;
    if (buf_u32(out, 16u + 12u * groups)) return -1;
    if (buf_u32(out, 0)) return -1; /* language */
    if (buf_u32(out, groups)) return -1;
    for (i = 0; i < ordered; i++) {
        int gid = order[i];
        if (buf_u32(out, glyphs[gid].cp)) return -1;
        if (buf_u32(out, glyphs[gid].cp)) return -1;
        if (buf_u32(out, (uint32_t)gid)) return -1;
    }
    return 0;
}

static int cmap_table(buf *out, const font_fixture_glyph *glyphs, int count, int bmp_only) {
    buf sub4;
    buf sub12;
    unsigned records;

    memset(&sub4, 0, sizeof(sub4));
    memset(&sub12, 0, sizeof(sub12));
    if (cmap4(&sub4, glyphs, count)) goto fail;
    if (!bmp_only) {
        if (cmap12(&sub12, glyphs, count)) goto fail;
    }
    records = bmp_only ? 1u : 2u;

    if (buf_u16(out, 0)) goto fail; /* version */
    if (buf_u16(out, records)) goto fail;
    /* Format 4 first: a face that has both must still be read correctly when a
     * reader takes the first subtable it understands. */
    if (buf_u16(out, 3) || buf_u16(out, 1)) goto fail;
    if (buf_u32(out, 4u + 8u * records)) goto fail;
    if (!bmp_only) {
        if (buf_u16(out, 3) || buf_u16(out, 10)) goto fail;
        if (buf_u32(out, 4u + 8u * records + (uint32_t)sub4.n)) goto fail;
    }
    if (buf_bytes(out, sub4.d, sub4.n)) goto fail;
    if (!bmp_only && buf_bytes(out, sub12.d, sub12.n)) goto fail;
    buf_free(&sub4);
    buf_free(&sub12);
    return 0;
fail:
    buf_free(&sub4);
    buf_free(&sub12);
    return -1;
}

/* ---------- name ---------- */

static int name_table(buf *out, const char *family) {
    buf utf16;
    size_t i = 0;
    size_t len = family ? strlen(family) : 0;

    memset(&utf16, 0, sizeof(utf16));
    while (i < len) {
        unsigned char c = (unsigned char)family[i];
        uint32_t cp;
        if (c < 0x80) {
            cp = c;
            i += 1;
        } else if ((c & 0xe0) == 0xc0 && i + 1 < len) {
            cp = ((uint32_t)(c & 0x1fu) << 6) | (uint32_t)((unsigned char)family[i + 1] & 0x3fu);
            i += 2;
        } else if ((c & 0xf0) == 0xe0 && i + 2 < len) {
            cp = ((uint32_t)(c & 0x0fu) << 12) |
                 ((uint32_t)((unsigned char)family[i + 1] & 0x3fu) << 6) |
                 (uint32_t)((unsigned char)family[i + 2] & 0x3fu);
            i += 3;
        } else {
            cp = 0xfffd;
            i += 1;
        }
        if (cp >= 0x10000u) {
            uint32_t v = cp - 0x10000u;
            if (buf_u16(&utf16, 0xd800u + (v >> 10))) goto fail;
            if (buf_u16(&utf16, 0xdc00u + (v & 0x3ffu))) goto fail;
        } else if (buf_u16(&utf16, cp)) {
            goto fail;
        }
    }

    if (buf_u16(out, 0)) goto fail;      /* format 0 */
    if (buf_u16(out, 1)) goto fail;      /* one record */
    if (buf_u16(out, 18)) goto fail;     /* stringOffset = 6 + 12 */
    if (buf_u16(out, 3) || buf_u16(out, 1) || buf_u16(out, 0x409)) goto fail;
    if (buf_u16(out, 1)) goto fail;      /* nameID 1 = family */
    if (buf_u16(out, (unsigned)utf16.n)) goto fail;
    if (buf_u16(out, 0)) goto fail;      /* offset within the string area */
    if (buf_bytes(out, utf16.d, utf16.n)) goto fail;
    buf_free(&utf16);
    return 0;
fail:
    buf_free(&utf16);
    return -1;
}

/* ---------- the file ---------- */

typedef struct pending_table {
    uint32_t tag;
    buf data;
} pending_table;

int font_fixture_build(const char *family, const font_fixture_glyph *glyphs, int count,
                       int bmp_only, unsigned char **out, size_t *out_len) {
    pending_table tables[8];
    int n = 0;
    buf glyf;
    buf loca;
    buf hmtx;
    int i;
    int rc = -1;
    buf file;
    size_t offset;
    unsigned glyph_offsets[16];
    int xmin, ymin, xmax, ymax;
    int advance_max = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!out || !out_len || !glyphs || count <= 0 || count > 16) return -1;

    memset(tables, 0, sizeof(tables));
    memset(&glyf, 0, sizeof(glyf));
    memset(&loca, 0, sizeof(loca));
    memset(&hmtx, 0, sizeof(hmtx));
    memset(&file, 0, sizeof(file));

    /* glyf + loca, built together because one is a table of offsets into the
     * other. */
    for (i = 0; i < count; i++) {
        glyph_offsets[i] = (unsigned)glyf.n;
        xmin = ymin = xmax = ymax = 0;
        if (glyph_write(&glyf, &glyphs[i], &xmin, &ymin, &xmax, &ymax)) goto done;
        if (buf_u16(&hmtx, (unsigned)(glyphs[i].advance & 0xffff))) goto done;
        if (buf_s16(&hmtx, xmin)) goto done;
        if (glyphs[i].advance > advance_max) advance_max = glyphs[i].advance;
    }
    glyph_offsets[count] = (unsigned)glyf.n;
    for (i = 0; i <= count; i++) {
        if (buf_u32(&loca, glyph_offsets[i])) goto done;
    }

    tables[n].tag = 0x68656164u; /* head */
    if (buf_u32(&tables[n].data, 0x00010000u) || buf_u32(&tables[n].data, 0x00010000u) ||
        buf_u32(&tables[n].data, 0) || buf_u32(&tables[n].data, 0x5f0f3cf5u) ||
        buf_u16(&tables[n].data, 0x0003) || buf_u16(&tables[n].data, 1024)) {
        goto done;
    }
    for (i = 0; i < 4; i++) { /* created, modified */
        if (buf_u32(&tables[n].data, 0)) goto done;
    }
    if (buf_s16(&tables[n].data, 128) || buf_s16(&tables[n].data, 128) ||
        buf_s16(&tables[n].data, 896) || buf_s16(&tables[n].data, 896)) {
        goto done;
    }
    if (buf_u16(&tables[n].data, 0) || buf_u16(&tables[n].data, 8) ||
        buf_u16(&tables[n].data, 2) || buf_u16(&tables[n].data, 1) ||
        buf_u16(&tables[n].data, 0)) {
        goto done; /* macStyle, lowestRecPPEM, direction, indexToLocFormat=1, glyphDataFormat */
    }
    n++;

    tables[n].tag = 0x68686561u; /* hhea */
    if (buf_u32(&tables[n].data, 0x00010000u) || buf_s16(&tables[n].data, 800) ||
        buf_s16(&tables[n].data, -200) || buf_s16(&tables[n].data, 0) ||
        buf_u16(&tables[n].data, (unsigned)advance_max) || buf_s16(&tables[n].data, 128) ||
        buf_s16(&tables[n].data, 128) || buf_s16(&tables[n].data, 896) ||
        buf_s16(&tables[n].data, 1) || buf_s16(&tables[n].data, 0) ||
        buf_s16(&tables[n].data, 0)) {
        goto done;
    }
    for (i = 0; i < 5; i++) {
        /* Four reserved fields and metricDataFormat, which is always zero. */
        if (buf_s16(&tables[n].data, 0)) goto done;
    }
    if (buf_u16(&tables[n].data, (unsigned)count)) goto done; /* numberOfHMetrics */
    n++;

    tables[n].tag = 0x6d617870u; /* maxp */
    if (buf_u32(&tables[n].data, 0x00010000u) || buf_u16(&tables[n].data, (unsigned)count)) {
        goto done;
    }
    for (i = 0; i < 13; i++) {
        if (buf_u16(&tables[n].data, 0)) goto done;
    }
    n++;

    tables[n].tag = 0x686d7478u; /* hmtx */
    tables[n].data = hmtx;
    memset(&hmtx, 0, sizeof(hmtx));
    n++;

    tables[n].tag = 0x636d6170u; /* cmap */
    if (cmap_table(&tables[n].data, glyphs, count, bmp_only)) goto done;
    n++;

    tables[n].tag = 0x6c6f6361u; /* loca */
    tables[n].data = loca;
    memset(&loca, 0, sizeof(loca));
    n++;

    tables[n].tag = 0x676c7966u; /* glyf */
    tables[n].data = glyf;
    memset(&glyf, 0, sizeof(glyf));
    n++;

    tables[n].tag = 0x6e616d65u; /* name */
    if (name_table(&tables[n].data, family)) goto done;
    n++;

    /* Directory, then the tables in the order they were built. */
    if (buf_u32(&file, 0x00010000u) || buf_u16(&file, (unsigned)n) ||
        buf_u16(&file, (unsigned)(16u << log2_floor((unsigned)n))) ||
        buf_u16(&file, log2_floor((unsigned)n)) ||
        buf_u16(&file, (unsigned)n * 16u - (16u << log2_floor((unsigned)n)))) {
        goto done;
    }
    offset = 12 + 16 * (size_t)n;
    for (i = 0; i < n; i++) {
        if (buf_u32(&file, tables[i].tag) || buf_u32(&file, 0)) goto done; /* checksum */
        if (buf_u32(&file, (uint32_t)offset) || buf_u32(&file, (uint32_t)tables[i].data.n)) {
            goto done;
        }
        offset += (tables[i].data.n + 3u) & ~(size_t)3u;
    }
    for (i = 0; i < n; i++) {
        if (buf_bytes(&file, tables[i].data.d, tables[i].data.n) || buf_align4(&file)) {
            goto done;
        }
    }

    *out = file.d;
    *out_len = file.n;
    file.d = NULL;
    file.n = file.cap = 0;
    rc = 0;

done:
    for (i = 0; i < 8; i++) buf_free(&tables[i].data);
    buf_free(&glyf);
    buf_free(&loca);
    buf_free(&hmtx);
    buf_free(&file);
    return rc;
}
