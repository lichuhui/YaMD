#include "service/pdf.h"
#include "service/i18n.h"

#include "core/font.h"
#include "core/font_chain.h"
#include "core/layout.h"
#include "core/md.h"
#include "core/theme.h"
#include "core/diag.h"
#include "core/zlib.h"
#include "core/utf8.h"
#include "service/image.h"
#include "service/image_jpeg.h"
#include "service/io.h"
#include "service/theme.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Page content streams at or above this size are zlib/FlateDecode compressed
 * when that actually shrinks them; tiny streams keep their raw bytes. */
#define PDF_CONTENT_COMPRESS_MIN 256u
#define PDF_CONTENT_COMPRESS_EFFORT 2

/* Embedded pictures are scaled down (never up) to fit this DPI at their
 * largest on-page size in points, then encoded as lossless Flate or JPEG
 * (JPEG only when it saves at least 25% over the lossless candidate). */
#define PDF_IMAGE_DPI 200.0
#define PDF_IMAGE_JPEG_QUALITY 85

/* --------------------------------------------------------------------------
 * Small helpers
 * -------------------------------------------------------------------------- */

static void pdf_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static int pdf_puts(yamd_md_buf *b, const char *s) { return yamd_md_buf_puts(b, s); }

static int pdf_append(yamd_md_buf *b, const void *data, size_t len) {
    return yamd_md_buf_append(b, (const char *)data, len);
}

/* Fixed-point formatting for the hot page-content emitters. The content
 * stream has hundreds of thousands of operators; formatting each through
 * printf dominated the export time. The helpers append into a caller's stack
 * buffer, which is then added to the page stream in one call. */
static int pdf_b_puts(char *buf, size_t cap, size_t *n, const char *s) {
    size_t len = strlen(s);
    if (*n + len > cap) return 0;
    memcpy(buf + *n, s, len);
    *n += len;
    return 1;
}

static int pdf_b_u64(char *buf, size_t cap, size_t *n, unsigned long long v) {
    char digits[24];
    int k = 0;
    do {
        digits[k++] = (char)('0' + (int)(v % 10ull));
        v /= 10ull;
    } while (v != 0);
    while (k > 0) {
        if (*n + 1 > cap) return 0;
        buf[(*n)++] = digits[--k];
    }
    return 1;
}

static int pdf_b_fixed(char *buf, size_t cap, size_t *n, double v, int decimals) {
    unsigned long long scale = 1, q, ip, fp;
    int k;
    if (!(v == v)) v = 0.0;
    if (v < 0.0) {
        if (!pdf_b_puts(buf, cap, n, "-")) return 0;
        v = -v;
    }
    for (k = 0; k < decimals; k++) scale *= 10ull;
    if (v > 1.0e15) v = 1.0e15;
    q = (unsigned long long)(v * (double)scale + 0.5);
    ip = q / scale;
    fp = q % scale;
    if (!pdf_b_u64(buf, cap, n, ip)) return 0;
    if (decimals > 0) {
        char frac[8];
        if (!pdf_b_puts(buf, cap, n, ".")) return 0;
        for (k = decimals - 1; k >= 0; k--) {
            frac[k] = (char)('0' + (int)(fp % 10ull));
            fp /= 10ull;
        }
        if (*n + (size_t)decimals > cap) return 0;
        memcpy(buf + *n, frac, (size_t)decimals);
        *n += (size_t)decimals;
    }
    return 1;
}

static int pdf_printf(yamd_md_buf *b, const char *fmt, ...) {
    char tmp[1024];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < 0) return 0;
    if ((size_t)n >= sizeof tmp) return 0;
    return yamd_md_buf_append(b, tmp, (size_t)n);
}

static int pdf_ascii_ieq(const char *s, const char *lit) {
    size_t i;
    if (!s || !lit) return 0;
    for (i = 0; s[i] && lit[i]; i++) {
        unsigned char a = (unsigned char)s[i];
        unsigned char b = (unsigned char)lit[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + ('a' - 'A'));
        if (a != b) return 0;
    }
    return s[i] == '\0' && lit[i] == '\0';
}

static char *pdf_strdup(const char *s, size_t len) {
    char *out = (char *)malloc(len + 1);
    if (!out) return NULL;
    if (len) memcpy(out, s, len);
    out[len] = '\0';
    return out;
}

static char *pdf_strdup0(const char *s) {
    if (!s) s = "";
    return pdf_strdup(s, strlen(s));
}

/* --------------------------------------------------------------------------
 * Options: paper and margins
 * -------------------------------------------------------------------------- */

void yamd_pdf_options_init(yamd_pdf_options *options) {
    if (!options) return;
    memset(options, 0, sizeof *options);
    options->paper = "a4";
    options->margins = "57";
    options->bookmarks = 1;
}

int yamd_pdf_paper_size(const char *paper, double *width, double *height) {
    static const struct {
        const char *name;
        double w, h;
    } k_sizes[] = {
        {"a3", 841.89, 1190.55},
        {"a4", 595.28, 841.89},
        {"a5", 419.53, 595.28},
        {"letter", 612.0, 792.0},
        {"legal", 612.0, 1008.0},
    };
    size_t i;
    const char *p;

    if (!paper || !paper[0]) paper = "a4";
    for (i = 0; i < sizeof k_sizes / sizeof k_sizes[0]; i++) {
        if (pdf_ascii_ieq(paper, k_sizes[i].name)) {
            if (width) *width = k_sizes[i].w;
            if (height) *height = k_sizes[i].h;
            return 1;
        }
    }
    /* Custom "WxH" in points. */
    p = paper;
    {
        char *end = NULL;
        double w = 0.0, h = 0.0;
        while (*p == ' ' || *p == '\t') p++;
        w = strtod(p, &end);
        if (end == p || !(w > 0.0)) return 0;
        p = end;
        while (*p == ' ' || *p == '\t') p++;
        if (*p != 'x' && *p != 'X') return 0;
        p++;
        while (*p == ' ' || *p == '\t') p++;
        h = strtod(p, &end);
        if (end == p || !(h > 0.0)) return 0;
        while (*end == ' ' || *end == '\t') end++;
        if (*end != '\0') return 0;
        if (width) *width = w;
        if (height) *height = h;
        return 1;
    }
}

int yamd_pdf_parse_margins(const char *margins, double margins_out[4]) {
    char buf[128];
    double vals[4];
    int count = 0, i;
    char *p;
    size_t len;

    if (!margins_out) return 0;
    if (!margins || !margins[0]) {
        for (i = 0; i < 4; i++) margins_out[i] = 57.0;
        return 1;
    }
    len = strlen(margins);
    if (len >= sizeof buf) return 0;
    memcpy(buf, margins, len + 1);
    p = buf;
    while (*p) {
        char *end = NULL;
        double v;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (count >= 4) return 0;
        v = strtod(p, &end);
        if (end == p || !(v >= 0.0) || v != v) return 0;
        vals[count++] = v;
        p = end;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p != '\0') return 0;
    }
    if (count == 0) {
        for (i = 0; i < 4; i++) margins_out[i] = 57.0;
        return 1;
    }
    if (count == 1) {
        for (i = 0; i < 4; i++) margins_out[i] = vals[0];
        return 1;
    }
    if (count != 4) return 0;
    for (i = 0; i < 4; i++) margins_out[i] = vals[i];
    return 1;
}

/* --------------------------------------------------------------------------
 * PDF objects and buffers
 * -------------------------------------------------------------------------- */

typedef struct pdf_obj {
    unsigned char *data;
    size_t len;
} pdf_obj;

typedef struct pdf_doc {
    pdf_obj *objs;
    int count;
    int cap;
} pdf_doc;

static int pdf_reserve(pdf_doc *doc) {
    if (doc->count == doc->cap) {
        int next = doc->cap ? doc->cap * 2 : 64;
        pdf_obj *grown = (pdf_obj *)realloc(doc->objs, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        doc->objs = grown;
        doc->cap = next;
    }
    doc->objs[doc->count].data = NULL;
    doc->objs[doc->count].len = 0;
    doc->count++;
    return doc->count; /* ids are 1-based; index is id - 1 */
}

static int pdf_set_copy(pdf_doc *doc, int id, const void *data, size_t len) {
    unsigned char *copy;
    if (id <= 0 || id > doc->count) return 0;
    copy = (unsigned char *)malloc(len ? len : 1);
    if (!copy) return 0;
    if (len) memcpy(copy, data, len);
    free(doc->objs[id - 1].data);
    doc->objs[id - 1].data = copy;
    doc->objs[id - 1].len = len;
    return 1;
}

static int pdf_set_str(pdf_doc *doc, int id, const char *s) {
    return pdf_set_copy(doc, id, s, s ? strlen(s) : 0);
}

static int pdf_set_buf(pdf_doc *doc, int id, yamd_md_buf *b) {
    if (id <= 0 || id > doc->count) return 0;
    free(doc->objs[id - 1].data);
    doc->objs[id - 1].data = (unsigned char *)b->data;
    doc->objs[id - 1].len = b->len;
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    return 1;
}

/* --------------------------------------------------------------------------
 * Document context
 * -------------------------------------------------------------------------- */

typedef struct pdf_map {
    uint32_t gid;
    uint32_t cp;
    int width; /* 1000-unit glyph width for /W */
} pdf_map;

typedef struct pdf_font {
    const yamd_face *face; /* NULL: built-in Helvetica or Symbol */
    int symbol;            /* 1: built-in Symbol font for math/Greek glyphs */
    int res_no;            /* 1-based resource number (/F1 ...) */
    pdf_map *maps;
    int map_count;
    int map_cap;
    unsigned char *glyph_seen; /* indexed by glyph id, sized at font creation */
    int glyph_seen_count;
    int obj_font, obj_cid, obj_desc, obj_file, obj_tounicode;
} pdf_font;

typedef struct pdf_image {
    char *url;
    int width, height;
    double disp_w, disp_h; /* largest drawn size in PDF points */
    unsigned char *rgb;
    int res_no; /* 0 when unavailable */
    int obj_id;
} pdf_image;

typedef enum pdf_item_kind {
    PDF_ITEM_FILL = 0,
    PDF_ITEM_RUN,
    PDF_ITEM_IMAGE,
    PDF_ITEM_LINE,
    PDF_ITEM_CURVE
} pdf_item_kind;

typedef struct pdf_item {
    int kind;
    double x, y, w, h;
    double x2, y2, thick; /* PDF_ITEM_LINE: end point and stroke width */
    double c1x, c1y, c2x, c2y; /* PDF_ITEM_CURVE: cubic control points */
    yamd_rgba color;
    char *text;
    size_t text_len;
    unsigned style;
    double size;
    double baseline;
    int image; /* index into ctx->image_list */
    size_t src_start, src_end;
} pdf_item;

typedef struct pdf_flow {
    double top;
    double h;
    int break_before;
    int hard_break; /* unconditional page break at `top` (FR-IO-009 HTML break) */
} pdf_flow;

typedef struct pdf_heading {
    char *slug;
    char *text;
    int level;
    double top; /* -1 when no box was laid out for it */
} pdf_heading;

typedef struct pdf_link {
    size_t start, end;
    const char *url;
} pdf_link;

typedef struct pdf_page {
    yamd_md_buf content;
    yamd_md_buf annots;
    int obj_page;
    int obj_content;
} pdf_page;

/* One character's glyph resolution, cached for the page emission pass. The
 * dataset documents repeat a small alphabet across tens of thousands of runs;
 * without the cache each character paid a chain lookup, a font lookup and a
 * spinlocked advance query. */
#define PDF_GLYPH_CACHE_SIZE 1024u
typedef struct pdf_glyph_cache {
    uint32_t cp;
    unsigned mono;
    int used;
    int font_idx;
    int emb;
    double advance_em;
    unsigned char out[4];
    unsigned char out_len;
} pdf_glyph_cache;

typedef struct pdf_ctx {
    const yamd_pdf_options *opt;
    const yamd_font_chain *fonts;
    yamd_image_cache *images;
    yamd_md_document *md;
    yamd_box *column;
    yamd_theme theme;
    pdf_doc doc;
    double page_w, page_h;
    double margin[4]; /* top, right, bottom, left */
    double content_w, content_h;
    double content_left, content_top;
    double body_size;
    pdf_item *items;
    int item_count, item_cap;
    pdf_flow *flow;
    int flow_count, flow_cap;
    pdf_font *font_list;
    int font_count, font_cap;
    pdf_image *image_list;
    int image_count, image_cap;
    pdf_heading *headings;
    int heading_count, heading_cap;
    int heading_box_index;
    int h1_line_seen;
    pdf_link *links;
    int link_count, link_cap;
    double *breaks;
    int page_count, break_cap;
    double *html_breaks; /* document-space y positions of forced HTML breaks */
    int html_break_count, html_break_cap;
    pdf_page *pages;
    int obj_catalog, obj_pages, obj_info, obj_resources;
    int outline_root;
    int outline_count;
    pdf_glyph_cache *glyph_cache;
    int (*cancelled)(void *user);
    void *cancel_user;
    char *err;
    size_t err_cap;
} pdf_ctx;

static int pdf_is_cancelled(pdf_ctx *ctx) {
    return ctx->cancelled && ctx->cancelled(ctx->cancel_user);
}

static void pdf_ctx_free(pdf_ctx *ctx) {
    int i, j;
    if (!ctx) return;
    if (ctx->column) yamd_box_free(ctx->column);
    if (ctx->md) yamd_md_free(ctx->md);
    for (i = 0; i < ctx->item_count; i++) free(ctx->items[i].text);
    free(ctx->items);
    free(ctx->flow);
    free(ctx->glyph_cache);
    for (i = 0; i < ctx->font_count; i++) {
        free(ctx->font_list[i].maps);
        free(ctx->font_list[i].glyph_seen);
    }
    free(ctx->font_list);
    for (i = 0; i < ctx->image_count; i++) {
        free(ctx->image_list[i].url);
        free(ctx->image_list[i].rgb);
    }
    free(ctx->image_list);
    for (i = 0; i < ctx->heading_count; i++) {
        free(ctx->headings[i].slug);
        free(ctx->headings[i].text);
    }
    free(ctx->headings);
    free(ctx->links);
    free(ctx->breaks);
    free(ctx->html_breaks);
    if (ctx->pages) {
        for (i = 0; i < ctx->page_count; i++) {
            yamd_md_buf_free(&ctx->pages[i].content);
            yamd_md_buf_free(&ctx->pages[i].annots);
        }
        free(ctx->pages);
    }
    for (j = 0; j < ctx->doc.count; j++) free(ctx->doc.objs[j].data);
    free(ctx->doc.objs);
}

/* --------------------------------------------------------------------------
 * Colours
 * -------------------------------------------------------------------------- */

static yamd_rgba pdf_blend_over(yamd_rgba fg, yamd_rgba bg) {
    yamd_rgba out;
    if (fg.a == 255 || fg.a == 0) return fg;
    out.r = (unsigned char)((fg.r * fg.a + bg.r * (255 - fg.a)) / 255);
    out.g = (unsigned char)((fg.g * fg.a + bg.g * (255 - fg.a)) / 255);
    out.b = (unsigned char)((fg.b * fg.a + bg.b * (255 - fg.a)) / 255);
    out.a = 255;
    return out;
}

static yamd_rgba pdf_color(const pdf_ctx *ctx, yamd_rgba c) {
    yamd_rgba bg = yamd_theme_color(&ctx->theme, YAMD_THEME_BACKGROUND);
    return pdf_blend_over(c, bg);
}

/* --------------------------------------------------------------------------
 * Headings: plain text, slugs, document order
 * -------------------------------------------------------------------------- */

static void pdf_heading_text(const yamd_md_node *node, yamd_md_buf *out) {
    const yamd_md_node *child;
    if (node->type == YAMD_MD_TEXT || node->type == YAMD_MD_CODE) {
        if (node->literal && node->literal_len)
            (void)pdf_append(out, node->literal, node->literal_len);
        return;
    }
    if (node->type == YAMD_MD_SOFTBREAK || node->type == YAMD_MD_LINEBREAK) {
        (void)pdf_puts(out, " ");
        return;
    }
    if (node->type == YAMD_MD_FOOTNOTE_REF) return;
    for (child = node->first_child; child; child = child->next)
        pdf_heading_text(child, out);
}

static void pdf_anchor_base(const yamd_md_node *heading, yamd_md_buf *slug) {
    yamd_md_buf plain;
    size_t i;
    yamd_md_buf_init(&plain);
    pdf_heading_text(heading, &plain);
    for (i = 0; i < plain.len; i++) {
        unsigned char c = (unsigned char)plain.data[i];
        if (c >= 0x80) {
            (void)pdf_append(slug, &c, 1);
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            (void)pdf_append(slug, &c, 1);
        } else if (c >= 'A' && c <= 'Z') {
            char l = (char)(c + ('a' - 'A'));
            (void)pdf_append(slug, &l, 1);
        } else if (c == ' ' || c == '\t' || c == '-') {
            if (slug->len > 0 && slug->data[slug->len - 1] != '-')
                (void)pdf_append(slug, "-", 1);
        }
    }
    while (slug->len > 0 && slug->data[slug->len - 1] == '-') slug->len--;
    if (slug->len == 0) (void)pdf_puts(slug, "section");
    yamd_md_buf_free(&plain);
}

static int pdf_heading_add(pdf_ctx *ctx, const yamd_md_node *node) {
    yamd_md_buf slug, plain;
    char *slug_copy = NULL, *text_copy = NULL;
    int suffix = 0, i;

    if (ctx->heading_count == ctx->heading_cap) {
        int next = ctx->heading_cap ? ctx->heading_cap * 2 : 16;
        pdf_heading *grown =
            (pdf_heading *)realloc(ctx->headings, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->headings = grown;
        ctx->heading_cap = next;
    }
    yamd_md_buf_init(&plain);
    yamd_md_buf_init(&slug);
    pdf_heading_text(node, &plain);
    pdf_anchor_base(node, &slug);
    text_copy = pdf_strdup(plain.data ? plain.data : "", plain.len);
    yamd_md_buf_free(&plain);
    if (!text_copy) {
        yamd_md_buf_free(&slug);
        return 0;
    }
    for (;;) {
        char num[24];
        size_t start = slug.len;
        int collide = 0;
        if (suffix > 0) {
            int n = snprintf(num, sizeof num, "-%d", suffix);
            if (n > 0) (void)pdf_append(&slug, num, (size_t)n);
        }
        slug_copy = pdf_strdup(slug.data ? slug.data : "", slug.len);
        if (!slug_copy) {
            yamd_md_buf_free(&slug);
            free(text_copy);
            return 0;
        }
        for (i = 0; i < ctx->heading_count; i++) {
            if (strcmp(ctx->headings[i].slug, slug_copy) == 0) {
                collide = 1;
                break;
            }
        }
        if (!collide) break;
        free(slug_copy);
        slug_copy = NULL;
        slug.len = start;
        suffix++;
    }
    yamd_md_buf_free(&slug);
    ctx->headings[ctx->heading_count].slug = slug_copy;
    ctx->headings[ctx->heading_count].text = text_copy;
    ctx->headings[ctx->heading_count].level = node->level;
    ctx->headings[ctx->heading_count].top = -1.0;
    ctx->heading_count++;
    return 1;
}

static int pdf_collect_headings(pdf_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_HEADING) {
            if (!pdf_heading_add(ctx, child)) return 0;
        } else if (child->type == YAMD_MD_BLOCK_QUOTE || child->type == YAMD_MD_LIST ||
                   child->type == YAMD_MD_ITEM) {
            if (!pdf_collect_headings(ctx, child)) return 0;
        }
    }
    return 1;
}

static const pdf_heading *pdf_find_heading(const pdf_ctx *ctx, const char *slug) {
    int i;
    for (i = 0; i < ctx->heading_count; i++) {
        if (ctx->headings[i].top >= 0.0 && strcmp(ctx->headings[i].slug, slug) == 0)
            return &ctx->headings[i];
    }
    return NULL;
}

/* --------------------------------------------------------------------------
 * Links from the Markdown tree
 * -------------------------------------------------------------------------- */

static int pdf_collect_links(pdf_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    if (node->type == YAMD_MD_LINK && node->url) {
        if (ctx->link_count == ctx->link_cap) {
            int next = ctx->link_cap ? ctx->link_cap * 2 : 16;
            pdf_link *grown = (pdf_link *)realloc(ctx->links, (size_t)next * sizeof *grown);
            if (!grown) return 0;
            ctx->links = grown;
            ctx->link_cap = next;
        }
        ctx->links[ctx->link_count].start = node->start;
        ctx->links[ctx->link_count].end = node->end;
        ctx->links[ctx->link_count].url = node->url;
        ctx->link_count++;
    }
    for (child = node->first_child; child; child = child->next) {
        if (!pdf_collect_links(ctx, child)) return 0;
    }
    return 1;
}

static const char *pdf_run_link(const pdf_ctx *ctx, size_t start, size_t end) {
    int i;
    if (start == 0 && end == 0) return NULL;
    for (i = 0; i < ctx->link_count; i++) {
        if (end > ctx->links[i].start && start < ctx->links[i].end) return ctx->links[i].url;
    }
    return NULL;
}

/* --------------------------------------------------------------------------
 * Flattening the box tree into ordered items
 * -------------------------------------------------------------------------- */

static int pdf_add_fill(pdf_ctx *ctx, double x, double y, double w, double h, yamd_rgba color) {
    pdf_item *it;
    if (!(w > 0.0) || !(h > 0.0) || color.a == 0) return 1;
    if (ctx->item_count == ctx->item_cap) {
        int next = ctx->item_cap ? ctx->item_cap * 2 : 256;
        pdf_item *grown = (pdf_item *)realloc(ctx->items, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->items = grown;
        ctx->item_cap = next;
    }
    it = &ctx->items[ctx->item_count++];
    memset(it, 0, sizeof *it);
    it->kind = PDF_ITEM_FILL;
    it->x = x;
    it->y = y;
    it->w = w;
    it->h = h;
    it->color = pdf_color(ctx, color);
    it->image = -1;
    return 1;
}

static int pdf_add_line(pdf_ctx *ctx, double x0, double y0, double x1, double y1,
                        yamd_rgba color, double thick) {
    pdf_item *it;
    if (color.a == 0) return 1;
    if (ctx->item_count == ctx->item_cap) {
        int next = ctx->item_cap ? ctx->item_cap * 2 : 256;
        pdf_item *grown = (pdf_item *)realloc(ctx->items, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->items = grown;
        ctx->item_cap = next;
    }
    it = &ctx->items[ctx->item_count++];
    memset(it, 0, sizeof *it);
    it->kind = PDF_ITEM_LINE;
    it->x = x0;
    it->y = y0;
    it->x2 = x1;
    it->y2 = y1;
    it->thick = thick > 0.0 ? thick : 1.0;
    it->color = pdf_color(ctx, color);
    it->image = -1;
    return 1;
}

static int pdf_add_curve(pdf_ctx *ctx, double x0, double y0, double c1x, double c1y,
                         double c2x, double c2y, double x1, double y1, yamd_rgba color,
                         double thick) {
    pdf_item *it;
    if (color.a == 0) return 1;
    if (ctx->item_count == ctx->item_cap) {
        int next = ctx->item_cap ? ctx->item_cap * 2 : 256;
        pdf_item *grown = (pdf_item *)realloc(ctx->items, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->items = grown;
        ctx->item_cap = next;
    }
    it = &ctx->items[ctx->item_count++];
    memset(it, 0, sizeof *it);
    it->kind = PDF_ITEM_CURVE;
    it->x = x0;
    it->y = y0;
    it->x2 = x1;
    it->y2 = y1;
    it->c1x = c1x;
    it->c1y = c1y;
    it->c2x = c2x;
    it->c2y = c2y;
    it->thick = thick > 0.0 ? thick : 1.0;
    it->color = pdf_color(ctx, color);
    it->image = -1;
    return 1;
}

static int pdf_add_run(pdf_ctx *ctx, double x, double y, double w, double h, const char *text,
                       size_t text_len, unsigned style, double size, double baseline,
                       yamd_rgba color, size_t src_start, size_t src_end) {
    pdf_item *it;
    char *copy;
    if (!text || text_len == 0) return 1;
    if (ctx->item_count == ctx->item_cap) {
        int next = ctx->item_cap ? ctx->item_cap * 2 : 256;
        pdf_item *grown = (pdf_item *)realloc(ctx->items, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->items = grown;
        ctx->item_cap = next;
    }
    copy = pdf_strdup(text, text_len);
    if (!copy) return 0;
    it = &ctx->items[ctx->item_count++];
    memset(it, 0, sizeof *it);
    it->kind = PDF_ITEM_RUN;
    it->x = x;
    it->y = y;
    it->w = w;
    it->h = h;
    it->color = pdf_color(ctx, color);
    it->text = copy;
    it->text_len = text_len;
    it->style = style;
    it->size = size;
    it->baseline = baseline;
    it->image = -1;
    it->src_start = src_start;
    it->src_end = src_end;
    return 1;
}

static int pdf_image_index(pdf_ctx *ctx, const char *url) {
    const unsigned char *rgba = NULL;
    int width = 0, height = 0, i, x, y;
    pdf_image *img;
    yamd_rgba bg = yamd_theme_color(&ctx->theme, YAMD_THEME_BACKGROUND);

    if (!url || !url[0]) return -1;
    for (i = 0; i < ctx->image_count; i++) {
        if (strcmp(ctx->image_list[i].url, url) == 0) return i;
    }
    if (ctx->image_count == ctx->image_cap) {
        int next = ctx->image_cap ? ctx->image_cap * 2 : 8;
        pdf_image *grown = (pdf_image *)realloc(ctx->image_list, (size_t)next * sizeof *grown);
        if (!grown) return -1;
        ctx->image_list = grown;
        ctx->image_cap = next;
    }
    if (!ctx->image_list || ctx->image_count < 0 || ctx->image_count >= ctx->image_cap) return -1;
    img = &ctx->image_list[ctx->image_count];
    memset(img, 0, sizeof *img);
    img->url = pdf_strdup0(url);
    if (!img->url) return -1;
    if (ctx->images &&
        yamd_image_cache_pixels(ctx->images, url, strlen(url), &rgba, &width, &height) == 0 &&
        rgba && width > 0 && height > 0) {
        size_t count = (size_t)width * (size_t)height;
        img->rgb = (unsigned char *)malloc(count * 3);
        if (img->rgb) {
            for (y = 0; y < height; y++) {
                for (x = 0; x < width; x++) {
                    const unsigned char *px = rgba + ((size_t)y * (size_t)width + (size_t)x) * 4;
                    unsigned char *out = img->rgb + ((size_t)y * (size_t)width + (size_t)x) * 3;
                    unsigned a = px[3];
                    out[0] = (unsigned char)((px[0] * a + bg.r * (255 - a)) / 255);
                    out[1] = (unsigned char)((px[1] * a + bg.g * (255 - a)) / 255);
                    out[2] = (unsigned char)((px[2] * a + bg.b * (255 - a)) / 255);
                }
            }
            img->width = width;
            img->height = height;
            img->res_no = ctx->image_count + 1;
        }
    }
    ctx->image_count++;
    return ctx->image_count - 1;
}

static int pdf_add_image(pdf_ctx *ctx, const yamd_box *box, double ax, double ay,
                         yamd_theme_place inner) {
    int idx = pdf_image_index(ctx, box->text);
    if (idx >= 0 && ctx->image_list[idx].rgb) {
        pdf_item *it;
        pdf_image *im = &ctx->image_list[idx];
        if (box->w > im->disp_w) im->disp_w = box->w;
        if (box->h > im->disp_h) im->disp_h = box->h;
        if (ctx->item_count == ctx->item_cap) {
            int next = ctx->item_cap ? ctx->item_cap * 2 : 256;
            pdf_item *grown = (pdf_item *)realloc(ctx->items, (size_t)next * sizeof *grown);
            if (!grown) return 0;
            ctx->items = grown;
            ctx->item_cap = next;
        }
        it = &ctx->items[ctx->item_count++];
        memset(it, 0, sizeof *it);
        it->kind = PDF_ITEM_IMAGE;
        it->x = ax;
        it->y = ay;
        it->w = box->w;
        it->h = box->h;
        it->image = idx;
        return 1;
    }
    if (box->alt && box->alt[0]) {
        double size = box->size > 0.0 ? box->size : 16.0;
        yamd_rgba ink = yamd_theme_color(&ctx->theme, YAMD_THEME_TEXT_MUTED);
        return pdf_add_run(ctx, ax + 6.0, ay + (box->h - size) / 2.0, box->w - 12.0, size,
                           box->alt, strlen(box->alt), 0, size, size * 0.8, ink, 0, 0);
    }
    (void)inner;
    return 1;
}

static int pdf_add_flow(pdf_ctx *ctx, double top, double h, int break_before) {
    if (ctx->flow_count == ctx->flow_cap) {
        int next = ctx->flow_cap ? ctx->flow_cap * 2 : 128;
        pdf_flow *grown = (pdf_flow *)realloc(ctx->flow, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->flow = grown;
        ctx->flow_cap = next;
    }
    ctx->flow[ctx->flow_count].top = top;
    ctx->flow[ctx->flow_count].h = h;
    ctx->flow[ctx->flow_count].break_before = break_before;
    ctx->flow[ctx->flow_count].hard_break = 0;
    ctx->flow_count++;
    return 1;
}

/* GitHub Alert header for PDF export, mirroring core/render.c: a solid accent
 * badge with a kind-specific mark, then the canonical title in bold accent. */
static int pdf_alert_header(pdf_ctx *ctx, const yamd_box *box, double ax, double ay) {
    int kind = box->admonition;
    yamd_rgba accent = yamd_theme_admonition_accent(&ctx->theme, kind);
    yamd_rgba ink;
    const char *title = yamd_theme_admonition_title(kind);
    double s = YAMD_ALERT_ICON_SIZE;
    double ix = ax + YAMD_QUOTE_INDENT;
    double cy = ay + YAMD_QUOTE_PAD_Y + YAMD_ALERT_HEADER_HEIGHT * 0.5;
    double iy = cy - s * 0.5;
    double cx = ix + s * 0.5;
    double fsize = YAMD_ALERT_TITLE_FONT;
    double asc = ctx->fonts ? yamd_font_chain_ascent(ctx->fonts, fsize) : fsize * 0.8;
    double desc = ctx->fonts ? yamd_font_chain_descent(ctx->fonts, fsize) : fsize * 0.2;
    double baseline = cy - (asc + desc) * 0.5 + asc;

    if (yamd_theme_luminance(accent) > 0.35) {
        ink.r = 13; ink.g = 17; ink.b = 23; ink.a = 255;
    } else {
        ink.r = 255; ink.g = 255; ink.b = 255; ink.a = 255;
    }
    if (!pdf_add_fill(ctx, ix, iy, s, s, accent)) return 0;
    switch (kind) {
    case 2:
        if (!pdf_add_line(ctx, cx - 3.0, cy + 0.2, cx - 0.8, cy + 2.4, ink, 1.6)) return 0;
        if (!pdf_add_line(ctx, cx - 0.8, cy + 2.4, cx + 3.2, cy - 2.4, ink, 1.6)) return 0;
        break;
    case 3:
        if (!pdf_add_fill(ctx, cx - 0.9, cy - 3.5, 1.8, 4.4, ink)) return 0;
        if (!pdf_add_fill(ctx, cx - 0.95, cy + 1.8, 1.9, 1.9, ink)) return 0;
        break;
    case 4:
        if (!pdf_add_line(ctx, cx, cy - 3.4, cx - 3.6, cy + 3.1, ink, 1.4)) return 0;
        if (!pdf_add_line(ctx, cx - 3.6, cy + 3.1, cx + 3.6, cy + 3.1, ink, 1.4)) return 0;
        if (!pdf_add_line(ctx, cx + 3.6, cy + 3.1, cx, cy - 3.4, ink, 1.4)) return 0;
        break;
    case 5:
        if (!pdf_add_line(ctx, cx - 2.6, cy - 2.6, cx + 2.6, cy + 2.6, ink, 1.6)) return 0;
        if (!pdf_add_line(ctx, cx - 2.6, cy + 2.6, cx + 2.6, cy - 2.6, ink, 1.6)) return 0;
        break;
    default:
        if (!pdf_add_fill(ctx, cx - 0.95, cy - 3.6, 1.9, 1.9, ink)) return 0;
        if (!pdf_add_fill(ctx, cx - 0.9, cy - 0.9, 1.8, 4.4, ink)) return 0;
        break;
    }
    if (title && title[0]) {
        if (!pdf_add_run(ctx, ix + s + 8.0, ay, 0.0, 0.0, title, strlen(title), YAMD_FONT_BOLD,
                         fsize, baseline - ay, accent, 0, 0))
            return 0;
    }
    return 1;
}

static int pdf_surface(pdf_ctx *ctx, const yamd_box *box, double ax, double ay, double avail,
                       yamd_theme_place place) {
    switch (box->role) {
    case YAMD_BOX_ROLE_CODE:
        return pdf_add_fill(ctx, ax, ay, avail - ax, box->h,
                            yamd_theme_background(&ctx->theme, box, place));
    case YAMD_BOX_ROLE_TABLE: {
        yamd_rgba border = yamd_theme_color(&ctx->theme, YAMD_THEME_TABLE_BORDER);
        yamd_rgba page = yamd_theme_color(&ctx->theme, YAMD_THEME_BACKGROUND);
        double w = box->w > 0.0 ? box->w : (avail - ax);
        if (w <= 2.0 || box->h <= 2.0) return 1;
        if (!pdf_add_fill(ctx, ax, ay, w, box->h, border)) return 0;
        return pdf_add_fill(ctx, ax + 1.0, ay + 1.0, w - 2.0, box->h - 2.0, page);
    }
    case YAMD_BOX_ROLE_TABLE_HEAD: {
        yamd_rgba bg = yamd_theme_background(&ctx->theme, box, place);
        double w = box->w > 0.0 ? box->w : (avail - ax);
        return pdf_add_fill(ctx, ax + 1.0, ay + 1.0, w - 2.0, box->h - 1.0, bg);
    }
    case YAMD_BOX_ROLE_TABLE_ROW:
        if (box->shape)
            return pdf_add_fill(ctx, ax + 1.0, ay, box->w - 2.0, box->h,
                                yamd_theme_color(&ctx->theme, YAMD_THEME_TABLE_ALT_BACKGROUND));
        return 1;
    case YAMD_BOX_ROLE_QUOTE: {
        int alert = box->admonition >= 1 && box->admonition <= 5;
        yamd_rgba bg = alert ? yamd_theme_admonition_background(&ctx->theme, box->admonition)
                             : yamd_theme_color(&ctx->theme, YAMD_THEME_QUOTE_BACKGROUND);
        yamd_rgba bar = alert ? yamd_theme_admonition_accent(&ctx->theme, box->admonition)
                              : yamd_theme_color(&ctx->theme, YAMD_THEME_QUOTE_BAR);
        double bh = box->h - 20.0;
        if (bh < 4.0) bh = box->h * 0.5;
        if (!pdf_add_fill(ctx, ax, ay, avail - ax, box->h, bg)) return 0;
        if (bh > 0.0)
            if (!pdf_add_fill(ctx, ax + 10.0, ay + 10.0, 4.0, bh, bar)) return 0;
        if (alert && !pdf_alert_header(ctx, box, ax, ay)) return 0;
        return 1;
    }
    case YAMD_BOX_ROLE_RULE: {
        yamd_rgba rule = yamd_theme_color(&ctx->theme, YAMD_THEME_RULE);
        return pdf_add_fill(ctx, ax, ay, box->w, box->h, rule);
    }
    case YAMD_BOX_ROLE_TABLE_CELL: {
        yamd_rgba border = yamd_theme_color(&ctx->theme, YAMD_THEME_TABLE_BORDER);
        return pdf_add_fill(ctx, ax, ay + box->h - 1.0, box->w, 1.0, border);
    }
    default:
        return 1;
    }
}

/* ---- formula and diagram drawing (mirrors core/render.c) ----------------- */

static int pdf_diagram_arrow(pdf_ctx *ctx, double x0, double y0, double x1, double y1,
                             yamd_rgba color) {
    double dx = x1 - x0, dy = y1 - y0;
    double len = sqrt(dx * dx + dy * dy);
    double ux, uy;
    double head = 6.0;
    if (len < 1e-6) return 1;
    ux = dx / len;
    uy = dy / len;
    if (!pdf_add_line(ctx, x0, y0, x1, y1, color, 1.0)) return 0;
    if (!pdf_add_line(ctx, x1, y1, x1 - ux * head + uy * head * 0.6,
                      y1 - uy * head - ux * head * 0.6, color, 1.0))
        return 0;
    return pdf_add_line(ctx, x1, y1, x1 - ux * head - uy * head * 0.6,
                        y1 - uy * head + ux * head * 0.6, color, 1.0);
}

static double pdf_text_width(pdf_ctx *ctx, const char *text, double size) {
    if (!text || !text[0]) return 0.0;
    if (ctx->fonts) return yamd_font_chain_advance_utf8(ctx->fonts, text, strlen(text), size);
    return yamd_box_text_width(text) * size / YAMD_BOX_FONT_SIZE;
}

static int pdf_diagram_text_centered(pdf_ctx *ctx, const char *text, double x, double y,
                                     double w, double h, double size, yamd_rgba ink) {
    double tw, ascent, descent, tx, ty;
    if (!text || !text[0]) return 1;
    ascent = ctx->fonts ? yamd_font_chain_ascent(ctx->fonts, size) : size * 0.8;
    descent = ctx->fonts ? yamd_font_chain_descent(ctx->fonts, size) : size * 0.2;
    if (strchr(text, '\n')) {
        size_t len = strlen(text), i, start = 0;
        char *copy = (char *)malloc(len + 1u);
        int nlines = 1, li = 0, ok = 1;
        double lh = size * 1.4, ty0;
        if (!copy) return 0;
        for (i = 0; i < len; i++) if (text[i] == '\n') nlines++;
        memcpy(copy, text, len + 1);
        ty0 = y + (h - (double)nlines * lh) * 0.5 + (lh - (ascent + descent)) * 0.5 + ascent;
        for (i = 0; i <= len; i++) {
            if (i == len || copy[i] == '\n') {
                double lw, ltx, lty;
                copy[i] = '\0';
                lw = pdf_text_width(ctx, copy + start, size);
                ltx = x + (w - lw) / 2.0;
                lty = ty0 + (double)li * lh;
                if (ltx < x + 2.0) ltx = x + 2.0;
                if (!pdf_add_run(ctx, ltx, lty - size, lw, size, copy + start, strlen(copy + start),
                                 0, size, size, ink, 0, 0))
                    ok = 0;
                li++;
                start = i + 1;
            }
        }
        free(copy);
        return ok;
    }
    tw = pdf_text_width(ctx, text, size);
    tx = x + (w - tw) / 2.0;
    ty = y + (h - (ascent + descent)) / 2.0 + ascent;
    if (tx < x + 2.0) tx = x + 2.0;
    return pdf_add_run(ctx, tx, ty - size, tw, size, text, strlen(text), 0, size, size, ink, 0,
                       0);
}

static const yamd_box *pdf_diagram_endpoint(const yamd_box *canvas, const char *id,
                                            size_t idlen);


static const yamd_box *pdf_diagram_find(const yamd_box *canvas, yamd_box_type type,
                                        const char *id, size_t idlen) {
    const yamd_box *c;
    for (c = canvas->first_child; c; c = c->next) {
        if (c->type != type || !c->alt) continue;
        if (strlen(c->alt) == idlen && memcmp(c->alt, id, idlen) == 0) return c;
    }
    return NULL;
}

static const yamd_box *pdf_diagram_endpoint(const yamd_box *canvas, const char *id,
                                            size_t idlen) {
    const yamd_box *b = pdf_diagram_find(canvas, YAMD_BOX_DIAGRAM_NODE, id, idlen);
    return b ? b : pdf_diagram_find(canvas, YAMD_BOX_DIAGRAM_GROUP, id, idlen);
}

static void pdf_diagram_split_ids(const char *text, const char **a, size_t *alen, const char **b,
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

static int pdf_add_diagram(pdf_ctx *ctx, const yamd_box *canvas, double ax, double ay,
                           yamd_theme_place place) {
    const yamd_box *c;
    yamd_rgba border = yamd_theme_color(&ctx->theme, YAMD_THEME_TABLE_BORDER);
    yamd_rgba fill = yamd_theme_color(&ctx->theme, YAMD_THEME_INLINE_CODE_BACKGROUND);
    yamd_rgba ink = yamd_theme_foreground(&ctx->theme, canvas, place);
    yamd_rgba edge = yamd_theme_color(&ctx->theme, YAMD_THEME_TEXT_MUTED);
    int sequence = 0, enhanced = 0;
    yamd_diag_flow_palette pal;

    yamd_diag_flow_palette_for(&ctx->theme, &pal);
    for (c = canvas->first_child; c; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_MESSAGE || c->type == YAMD_BOX_DIAGRAM_ACTOR)
            sequence = 1;
        if (c->type == YAMD_BOX_DIAGRAM_EDGE && (c->style & YAMD_DIAG_EDGE_ENHANCED))
            enhanced = 1;
    }
    if (sequence) {
        for (c = canvas->first_child; c; c = c->next) {
            if (c->type != YAMD_BOX_DIAGRAM_ACTOR) continue;
            {
                double cx = ax + c->x + c->w / 2.0;
                if (!pdf_add_line(ctx, cx, ay + c->y + c->h, cx, ay + canvas->h - 4.0, edge,
                                  1.0))
                    return 0;
            }
        }
        for (c = canvas->first_child; c; c = c->next) {
            double x, y;
            if (c->type != YAMD_BOX_DIAGRAM_ACTIVATION) continue;
            x = ax + c->x;
            y = ay + c->y;
            if (!pdf_add_fill(ctx, x, y, c->w, c->h, fill)) return 0;
            if (!pdf_add_fill(ctx, x, y, c->w, 1.0, border)) return 0;
            if (!pdf_add_fill(ctx, x, y + c->h - 1.0, c->w, 1.0, border)) return 0;
            if (!pdf_add_fill(ctx, x, y, 1.0, c->h, border)) return 0;
            if (!pdf_add_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border)) return 0;
        }
        for (c = canvas->first_child; c; c = c->next) {
            const yamd_box *a, *b;
            const char *aid, *bid;
            size_t alen, blen;
            double x1, x2, y, mid, size;
            if (c->type != YAMD_BOX_DIAGRAM_MESSAGE) continue;
            pdf_diagram_split_ids(c->alt ? c->alt : "", &aid, &alen, &bid, &blen);
            a = pdf_diagram_find(canvas, YAMD_BOX_DIAGRAM_ACTOR, aid, alen);
            b = pdf_diagram_find(canvas, YAMD_BOX_DIAGRAM_ACTOR, bid, blen);
            if (!a || !b) continue;
            x1 = ax + a->x + a->w / 2.0;
            x2 = ax + b->x + b->w / 2.0;
            y = ay + c->y + c->h - 5.0;
            size = c->size > 0.0 ? c->size : 14.0;
            if (a == b) {
                double x0 = ax + a->x + a->w;
                double loop = 24.0;
                double y2 = y + 12.0;
                if (!pdf_add_line(ctx, x0, y, x0 + loop, y, edge, 1.0)) return 0;
                if (!pdf_add_line(ctx, x0 + loop, y, x0 + loop, y2, edge, 1.0)) return 0;
                if (!pdf_diagram_arrow(ctx, x0 + loop, y2, x0, y2, edge)) return 0;
                if (!pdf_diagram_text_centered(ctx, c->text, ax + c->x, ay + c->y, c->w,
                                               c->h - 6.0, size, ink))
                    return 0;
                continue;
            }
            if (fabs(x2 - x1) > 1e-6) {
                if (!pdf_diagram_arrow(ctx, x1, y, x2, y, edge)) return 0;
            }
            mid = (x1 + x2) / 2.0;
            if (!pdf_diagram_text_centered(ctx, c->text, mid - 80.0, ay + c->y, 160.0,
                                           c->h - 6.0, size, ink))
                return 0;
        }
    } else {
        for (c = canvas->first_child; c; c = c->next) {
            double x, y;
            if (c->type != YAMD_BOX_DIAGRAM_GROUP) continue;
            x = ax + c->x;
            y = ay + c->y;
            if (!pdf_add_fill(ctx, x, y, c->w, c->h, enhanced ? pal.group_fill : fill)) return 0;
            {
                yamd_rgba gbc = enhanced ? pal.group_stroke : border;
                if (!pdf_add_fill(ctx, x, y, c->w, 1.0, gbc)) return 0;
                if (!pdf_add_fill(ctx, x, y + c->h - 1.0, c->w, 1.0, gbc)) return 0;
                if (!pdf_add_fill(ctx, x, y, 1.0, c->h, gbc)) return 0;
                if (!pdf_add_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, gbc)) return 0;
            }
            if (!pdf_diagram_text_centered(ctx, c->text, x + 8.0, y + 3.0, c->w - 16.0, 28.0,
                                           13.0, ink))
                return 0;
        }
        for (c = canvas->first_child; c; c = c->next) {
            const yamd_box *from, *to;
            const char *fid, *tid;
            size_t flen, tlen;
            double x1, y1, x2, y2, dx, dy, len, ux, uy, r, hw, hh;
            double ex, ey, cx, cy, lx, ly;
            int curved;
            if (c->type != YAMD_BOX_DIAGRAM_EDGE) continue;
            if (enhanced && c->route && c->route_count >= 2) {
                int ri, dashed = (c->style & YAMD_DIAG_EDGE_DASHED) != 0u;
                int bidir = (c->style & YAMD_DIAG_EDGE_BIDIR) != 0u;
                double phase = 0.0;
                yamd_rgba ec = pal.edge;
                for (ri = 1; ri < c->route_count; ri++) {
                    double rx0 = ax + c->route[(ri - 1) * 2], ry0 = ay + c->route[(ri - 1) * 2 + 1];
                    double rx1 = ax + c->route[ri * 2], ry1 = ay + c->route[ri * 2 + 1];
                    double sdx = rx1 - rx0, sdy = ry1 - ry0;
                    double slen = sqrt(sdx * sdx + sdy * sdy), pos = 0.0;
                    if (slen < 1e-6) continue;
                    if (!dashed) {
                        if (!pdf_add_line(ctx, rx0, ry0, rx1, ry1, ec, 1.1)) return 0;
                    } else {
                        while (pos < slen) {
                            double cyc = fmod(phase + pos, 15.0);
                            double span = (cyc < 9.0) ? (9.0 - cyc) : (15.0 - cyc);
                            double endp = pos + span;
                            if (endp > slen) endp = slen;
                            if (cyc < 9.0 && endp > pos) {
                                double ta = pos / slen, tb = endp / slen;
                                if (!pdf_add_line(ctx, rx0 + sdx * ta, ry0 + sdy * ta,
                                                  rx0 + sdx * tb, ry0 + sdy * tb, ec, 1.1))
                                    return 0;
                            }
                            pos = endp;
                        }
                        phase = fmod(phase + slen, 15.0);
                    }
                }
                /* End arrowhead (small V bars matching screen direction). */
                {
                    double xt = ax + c->route[(c->route_count - 1) * 2];
                    double yt = ay + c->route[(c->route_count - 1) * 2 + 1];
                    int k = c->route_count - 2;
                    while (k > 0 && hypot(xt - (ax + c->route[k * 2]), yt - (ay + c->route[k * 2 + 1])) < 7.0)
                        k--;
                    {
                        double bxp = ax + c->route[k * 2], byp = ay + c->route[k * 2 + 1];
                        double ddx = xt - bxp, ddy = yt - byp, dl = sqrt(ddx * ddx + ddy * ddy);
                        if (dl > 1e-6) {
                            double aux0 = ddx / dl, auy0 = ddy / dl;
                            double abx = xt - aux0 * 8.5, aby = yt - auy0 * 8.5;
                            if (!pdf_add_line(ctx, xt, yt, abx - auy0 * 3.2, aby + aux0 * 3.2, ec, 1.1) ||
                                !pdf_add_line(ctx, xt, yt, abx + auy0 * 3.2, aby - aux0 * 3.2, ec, 1.1))
                                return 0;
                        }
                    }
                }
                if (bidir) {
                    double x0 = ax + c->route[0], y0 = ay + c->route[1];
                    int k = 1;
                    while (k < c->route_count - 1 &&
                           hypot(x0 - (ax + c->route[k * 2]), y0 - (ay + c->route[k * 2 + 1])) < 7.0)
                        k++;
                    {
                        double bxp = ax + c->route[k * 2], byp = ay + c->route[k * 2 + 1];
                        double ddx = x0 - bxp, ddy = y0 - byp, dl = sqrt(ddx * ddx + ddy * ddy);
                        if (dl > 1e-6) {
                            double aux0 = ddx / dl, auy0 = ddy / dl;
                            double abx = x0 - aux0 * 8.5, aby = y0 - auy0 * 8.5;
                            if (!pdf_add_line(ctx, x0, y0, abx - auy0 * 3.2, aby + aux0 * 3.2, ec, 1.1) ||
                                !pdf_add_line(ctx, x0, y0, abx + auy0 * 3.2, aby - aux0 * 3.2, ec, 1.1))
                                return 0;
                        }
                    }
                }
                if (c->text && c->text[0] && c->has_label_pos) {
                    double lsize = c->size > 0.0 ? c->size : 12.0;
                    int nlines = 1;
                    const char *pc;
                    double mlw = 0.0, blw, blh;
                    for (pc = c->text; *pc; pc++) {
                        if (*pc == '\n') nlines++;
                        mlw += 0.0;
                    }
                    /* Width estimate consistent with pdf text helper: CJK ~lsize, ASCII ~0.55*lsize. */
                    {
                        const char *q = c->text, *ls0 = c->text;
                        while (1) {
                            if (*q == '\n' || *q == '\0') {
                                double wsum = 0.0;
                                const char *rptr = ls0;
                                while (rptr < q) {
                                    unsigned char cc = (unsigned char)*rptr;
                                    int nb = cc < 0x80 ? 1 : (cc < 0xE0 ? 2 : (cc < 0xF0 ? 3 : 4));
                                    wsum += nb > 1 ? lsize * 0.95 : lsize * 0.56;
                                    rptr += nb;
                                }
                                if (wsum > mlw) mlw = wsum;
                                if (*q == '\0') break;
                                ls0 = q + 1;
                            }
                            q++;
                        }
                    }
                    blw = mlw + 12.0; if (blw < 28.0) blw = 28.0;
                    blh = (double)nlines * (lsize * 1.4) + 6.0;
                    if (!pdf_add_fill(ctx, ax + c->label_x - blw * 0.5, ay + c->label_y - blh * 0.5,
                                      blw, blh, pal.label_fill))
                        return 0;
                    if (!pdf_diagram_text_centered(ctx, c->text,
                                                   ax + c->label_x - blw * 0.5,
                                                   ay + c->label_y - blh * 0.5,
                                                   blw, blh, lsize, ink))
                        return 0;
                }
                continue;
            }
            pdf_diagram_split_ids(c->alt ? c->alt : c->text ? c->text : "", &fid, &flen, &tid,
                                  &tlen);
            from = pdf_diagram_endpoint(canvas, fid, flen);
            to = pdf_diagram_endpoint(canvas, tid, tlen);
            if (!from || !to) continue;
            x1 = ax + from->x + from->w / 2.0;
            y1 = ay + from->y + from->h / 2.0;
            x2 = ax + to->x + to->w / 2.0;
            y2 = ay + to->y + to->h / 2.0;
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
            if (c->style != 0u || from->type == YAMD_BOX_DIAGRAM_GROUP ||
                to->type == YAMD_BOX_DIAGRAM_GROUP) {
                double sw = from->w * 0.5 + 2.0, sh = from->h * 0.5 + 2.0, st;
                int dashed = (c->style & YAMD_DIAG_EDGE_DASHED) != 0u;
                int bidir = (c->style & YAMD_DIAG_EDGE_BIDIR) != 0u;
                double sx, sy;
                st = 1.0e9;
                if (fabs(ux) > 1e-9) {
                    double v = sw / fabs(ux);
                    if (v < st) st = v;
                }
                if (fabs(uy) > 1e-9) {
                    double v = sh / fabs(uy);
                    if (v < st) st = v;
                }
                if (st > len) st = 0.0;
                sx = x1 + ux * st;
                sy = y1 + uy * st;
                curved = 0;
                if (dashed) {
                    double total = sqrt((ex - sx) * (ex - sx) + (ey - sy) * (ey - sy));
                    double t = 0.0;
                    while (total > 1.0 && t < total - 6.0) {
                        double e = t + 6.0 < total ? t + 6.0 : total;
                        if (!pdf_add_line(ctx, sx + (ex - sx) * (t / total),
                                          sy + (ey - sy) * (t / total),
                                          sx + (ex - sx) * (e / total),
                                          sy + (ey - sy) * (e / total), edge, 1.0))
                            return 0;
                        t += 10.0;
                    }
                    if (!pdf_add_line(ctx, ex, ey, ex - ux * 7.0 + uy * 4.2,
                                      ey - uy * 7.0 - ux * 4.2, edge, 1.0) ||
                        !pdf_add_line(ctx, ex, ey, ex - ux * 7.0 - uy * 4.2,
                                      ey - uy * 7.0 + ux * 4.2, edge, 1.0))
                        return 0;
                    if (bidir && (!pdf_add_line(ctx, sx, sy, sx + ux * 7.0 - uy * 4.2,
                                                sy + uy * 7.0 + ux * 4.2, edge, 1.0) ||
                                  !pdf_add_line(ctx, sx, sy, sx + ux * 7.0 + uy * 4.2,
                                                sy + uy * 7.0 - ux * 4.2, edge, 1.0)))
                        return 0;
                } else if (bidir) {
                    if (!pdf_diagram_arrow(ctx, sx, sy, ex, ey, edge)) return 0;
                    if (!pdf_add_line(ctx, sx, sy, sx + ux * 7.0 - uy * 4.2,
                                      sy + uy * 7.0 + ux * 4.2, edge, 1.0) ||
                        !pdf_add_line(ctx, sx, sy, sx + ux * 7.0 + uy * 4.2,
                                      sy + uy * 7.0 - ux * 4.2, edge, 1.0))
                        return 0;
                } else {
                    if (!pdf_diagram_arrow(ctx, sx, sy, ex, ey, edge)) return 0;
                }
                lx = (sx + ex) * 0.5;
                ly = (sy + ey) * 0.5;
            } else if (curved) {
                double c1x, c1y, c2x, c2y, tx, ty, tl;
                cx = (x1 + ex) / 2.0;
                cy = (y1 + ey) / 2.0;
                if (fabs(dy) >= fabs(dx))
                    cx += 48.0;
                else
                    cy += 48.0;
                c1x = x1 + 2.0 / 3.0 * (cx - x1);
                c1y = y1 + 2.0 / 3.0 * (cy - y1);
                c2x = ex + 2.0 / 3.0 * (cx - ex);
                c2y = ey + 2.0 / 3.0 * (cy - ey);
                if (!pdf_add_curve(ctx, x1, y1, c1x, c1y, c2x, c2y, ex, ey, edge, 1.0)) return 0;
                tx = ex - cx;
                ty = ey - cy;
                tl = sqrt(tx * tx + ty * ty);
                if (tl > 1e-6) {
                    tx /= tl;
                    ty /= tl;
                    if (!pdf_add_line(ctx, ex, ey, ex - tx * 6.0 + ty * 3.6,
                                      ey - ty * 6.0 - tx * 3.6, edge, 1.0))
                        return 0;
                    if (!pdf_add_line(ctx, ex, ey, ex - tx * 6.0 - ty * 3.6,
                                      ey - ty * 6.0 + tx * 3.6, edge, 1.0))
                        return 0;
                }
                lx = 0.25 * x1 + 0.5 * cx + 0.25 * ex;
                ly = 0.25 * y1 + 0.5 * cy + 0.25 * ey;
            } else {
                if (!pdf_diagram_arrow(ctx, x1, y1, ex, ey, edge)) return 0;
            }
            if (c->text && c->text[0]) {
                double lsize = c->size > 0.0 ? c->size : 12.0;
                if (fabs(uy) >= fabs(ux)) {
                    if (!pdf_diagram_text_centered(ctx, c->text, lx - 40.0, ly - lsize * 0.5,
                                                   120.0, lsize, lsize, ink))
                        return 0;
                } else {
                    if (!pdf_diagram_text_centered(ctx, c->text, lx - 60.0,
                                                   ly - lsize * 0.5 - 8.0, 120.0, lsize, lsize,
                                                   ink))
                        return 0;
                }
            }
        }
    }
    for (c = canvas->first_child; c; c = c->next) {
        double x, y, size;
        if (c->type != YAMD_BOX_DIAGRAM_NODE && c->type != YAMD_BOX_DIAGRAM_ACTOR) continue;
        x = ax + c->x;
        y = ay + c->y;
        if (enhanced && c->type == YAMD_BOX_DIAGRAM_NODE) {
            yamd_rgba nf = pal.node_fill, nb = pal.node_stroke;
            size = c->size > 0.0 ? c->size : 14.0;
            if (c->shape == 2) {
                /* Diamond: scanline fill inside |dx|/hw + |dy|/hh <= 1 and 4 stroked edges. */
                int s;
                double hw = c->w * 0.5, hh = c->h * 0.5, cy0 = y + hh, cx0 = x + hw;
                for (s = 1; s < (int)hh * 2; s++) {
                    double dy0 = (s + 0.5) - hh;
                    double half = hw * (1.0 - fabs(dy0) / hh);
                    if (half > 0.2 && !pdf_add_fill(ctx, cx0 - half, y + (double)s, half * 2.0, 1.05, nf))
                        return 0;
                }
                if (!pdf_add_line(ctx, cx0, y, x + c->w, cy0, nb, 1.0) ||
                    !pdf_add_line(ctx, x + c->w, cy0, cx0, y + c->h, nb, 1.0) ||
                    !pdf_add_line(ctx, cx0, y + c->h, x, cy0, nb, 1.0) ||
                    !pdf_add_line(ctx, x, cy0, cx0, y, nb, 1.0))
                    return 0;
            } else if (c->shape == 6) {
                double eh = c->h * 0.30;
                if (eh > 22.0) eh = 22.0;
                if (eh < 10.0) eh = 10.0;
                if (!pdf_add_fill(ctx, x, y + eh * 0.5, c->w, c->h - eh * 0.5, nf)) return 0;
                if (!pdf_add_fill(ctx, x, y, c->w, eh * 0.5, nf)) return 0;
                if (!pdf_add_curve(ctx, x, y + eh * 0.5, x, y, x + c->w, y, x + c->w, y + eh * 0.5,
                                   nb, 1.0))
                    return 0;
                if (!pdf_add_curve(ctx, x, y + c->h - eh * 0.5, x, y + c->h,
                                   x + c->w, y + c->h, x + c->w, y + c->h - eh * 0.5, nb, 1.0))
                    return 0;
                if (!pdf_add_line(ctx, x, y + eh * 0.5, x, y + c->h - eh * 0.5, nb, 1.0) ||
                    !pdf_add_line(ctx, x + c->w, y + eh * 0.5, x + c->w, y + c->h - eh * 0.5, nb, 1.0))
                    return 0;
            } else {
                if (!pdf_add_fill(ctx, x, y, c->w, c->h, nf)) return 0;
                if (!pdf_add_fill(ctx, x, y, c->w, 1.0, nb) ||
                    !pdf_add_fill(ctx, x, y + c->h - 1.0, c->w, 1.0, nb) ||
                    !pdf_add_fill(ctx, x, y, 1.0, c->h, nb) ||
                    !pdf_add_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, nb))
                    return 0;
            }
            if (!pdf_diagram_text_centered(ctx, c->text, x, y, c->w, c->h, size, ink)) return 0;
            continue;
        }
        if (!pdf_add_fill(ctx, x, y, c->w, c->h, fill)) return 0;
        if (!pdf_add_fill(ctx, x, y, c->w, 1.0, border)) return 0;
        if (!pdf_add_fill(ctx, x, y + c->h - 1.0, c->w, 1.0, border)) return 0;
        if (!pdf_add_fill(ctx, x, y, 1.0, c->h, border)) return 0;
        if (!pdf_add_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border)) return 0;
        size = c->size > 0.0 ? c->size : 14.0;
        if (c->type == YAMD_BOX_DIAGRAM_NODE && c->shape == 6) {
            /* Cylinder: body fill + side walls + top ellipse approximation. */
            double eh = c->h * 0.30;
            if (eh > 22.0) eh = 22.0;
            if (eh < 10.0) eh = 10.0;
            if (!pdf_add_fill(ctx, x + 1.0, y + eh * 0.5, c->w - 2.0, c->h - eh, fill)) return 0;
            if (!pdf_add_curve(ctx, x, y + eh * 0.5, x, y, x + c->w, y, x + c->w, y + eh * 0.5,
                               border, 1.0))
                return 0;
            if (!pdf_add_curve(ctx, x, y + c->h - eh * 0.5, x, y + c->h,
                               x + c->w, y + c->h, x + c->w, y + c->h - eh * 0.5, border,
                               1.0))
                return 0;
            if (!pdf_add_line(ctx, x, y + eh * 0.5, x, y + c->h - eh * 0.5, border, 1.0) ||
                !pdf_add_line(ctx, x + c->w, y + eh * 0.5, x + c->w, y + c->h - eh * 0.5, border,
                              1.0))
                return 0;
        }
        if (!pdf_diagram_text_centered(ctx, c->text, x, y, c->w, c->h, size, ink)) return 0;
    }
    return 1;
}

static int pdf_walk(pdf_ctx *ctx, const yamd_box *box, double ox, double oy,
                    yamd_theme_place place, double avail, int h1_flag) {
    const yamd_box *child;
    double ax = ox + box->x;
    double ay = oy + box->y;
    yamd_theme_place inner = yamd_theme_place_child(place, box);
    int child_h1 = h1_flag;

    if (box->type == YAMD_BOX_BLOCK && box->role == YAMD_BOX_ROLE_HEADING) {
        int idx = ctx->heading_box_index++;
        int level = 1;
        if (idx < ctx->heading_count) {
            level = ctx->headings[idx].level;
            ctx->headings[idx].top = ay;
        } else if (box->first_child && box->first_child->first_child &&
                   box->first_child->first_child->size >= ctx->body_size * 1.75) {
            level = 1;
        } else {
            level = 2;
        }
        child_h1 = (level == 1);
        if (child_h1) ctx->h1_line_seen = 0;
    }
    if (box->type == YAMD_BOX_LINE) {
        if (!pdf_add_flow(ctx, ay, box->h, child_h1 && !ctx->h1_line_seen)) return 0;
        if (child_h1) ctx->h1_line_seen = 1;
    } else if (box->type == YAMD_BOX_RULE && box->role == YAMD_BOX_ROLE_RULE) {
        if (!pdf_add_flow(ctx, ay, box->h, 0)) return 0;
    } else if (box->type == YAMD_BOX_BLOCK && box->role == YAMD_BOX_ROLE_NONE) {
        /* A formula or diagram block: its root child is not a line box, so the
         * block itself is the flow entry that keeps pagination from running
         * through it. A block taller than one page gets extra slice entries at
         * content-height intervals so it splits across pages at natural size
         * instead of shrinking or spilling off the bottom. */
        double limit = ctx->content_h;
        if (!pdf_add_flow(ctx, ay, box->h, 0)) return 0;
        if (limit > 1.0 && box->h > limit + 0.01) {
            double k;
            for (k = 1.0; k * limit < box->h - 0.01; k += 1.0) {
                if (!pdf_add_flow(ctx, ay + k * limit, 0.02, 0)) return 0;
            }
        }
    }

    if (!pdf_surface(ctx, box, ax, ay, avail, place)) return 0;

    if (box->type == YAMD_BOX_CANVAS) {
        if (!pdf_add_diagram(ctx, box, ax, ay, inner)) return 0;
        return 1;
    }
    if (box->type == YAMD_BOX_TEXT) {
        double size = box->size > 0.0 ? box->size : (box->h > 0.0 ? box->h : YAMD_BOX_FONT_SIZE);
        if (box->text && box->text[0]) {
            yamd_rgba ink = yamd_theme_foreground(&ctx->theme, box, inner);
            if (!pdf_add_run(ctx, ax, ay, box->w, box->h, box->text, strlen(box->text), 0, size,
                             box->baseline, ink, 0, 0))
                return 0;
        }
        return 1;
    }
    if (box->type == YAMD_BOX_RULE && box->role == YAMD_BOX_ROLE_NONE) {
        /* A fraction bar inside a formula; horizontal rules are block surfaces
         * and were already painted by pdf_surface. */
        yamd_rgba rule = yamd_theme_foreground(&ctx->theme, box, inner);
        if (!pdf_add_fill(ctx, ax, ay, box->w, box->h, rule)) return 0;
        return 1;
    }
    if (box->type == YAMD_BOX_FRAME) {
        yamd_rgba border = yamd_theme_foreground(&ctx->theme, box, inner);
        double limit = box->w < box->h ? box->w : box->h;
        double th = box->size > 0.0 ? box->size : 1.0;
        if (th > limit) th = limit;
        if (box->w > 0.0 && box->h > 0.0) {
            if (!pdf_add_fill(ctx, ax, ay, box->w, th, border)) return 0;
            if (!pdf_add_fill(ctx, ax, ay + box->h - th, box->w, th, border)) return 0;
            if (!pdf_add_fill(ctx, ax, ay, th, box->h, border)) return 0;
            if (!pdf_add_fill(ctx, ax + box->w - th, ay, th, box->h, border)) return 0;
        }
        /* Children are walked below so the framed formula is drawn inside. */
    }
    if (box->type == YAMD_BOX_LINE_SEG) {
        yamd_rgba ink = yamd_theme_foreground(&ctx->theme, box, inner);
        double th = box->size > 0.0 ? box->size : 1.2;
        if (box->checked)
            return pdf_add_line(ctx, ax, ay + box->h, ax + box->w, ay, ink, th);
        return pdf_add_line(ctx, ax, ay, ax + box->w, ay + box->h, ink, th);
    }

    if (box->type == YAMD_BOX_RUN) {
        yamd_rgba bg = yamd_theme_background(&ctx->theme, box, inner);
        yamd_rgba ink = yamd_theme_foreground(&ctx->theme, box, inner);
        double size = box->size > 0.0 ? box->size : box->h;
        double baseline = ay + box->baseline;
        if (bg.a != 0) {
            if (!pdf_add_fill(ctx, ax, ay, box->w, box->h, bg)) return 0;
        }
        if (box->text && box->text[0]) {
            if (!pdf_add_run(ctx, ax, ay, box->w, box->h, box->text, strlen(box->text),
                             box->style, size, box->baseline, ink, box->src_start,
                             box->src_end))
                return 0;
        }
        if (box->style & YAMD_FONT_STRIKE) {
            if (!pdf_add_fill(ctx, ax, baseline - size * 0.30, box->w, 1.0, ink)) return 0;
        }
        if (box->style & YAMD_FONT_LINK) {
            double off = size * 0.15;
            if (off < 2.0) off = 2.0;
            if (!pdf_add_fill(ctx, ax, baseline + off, box->w, 1.0, ink)) return 0;
        } else if (box->style & YAMD_FONT_UNDERLINE) {
            if (!pdf_add_fill(ctx, ax, baseline + 2.0, box->w, 1.0, ink)) return 0;
        }
    } else if (box->type == YAMD_BOX_IMAGE) {
        if (!pdf_add_image(ctx, box, ax, ay, inner)) return 0;
    } else if (box->type == YAMD_BOX_CHECKBOX) {
        double size = box->w < box->h ? box->w : box->h;
        if (size > 4.0) {
            double pad = size * 0.10;
            double x = ax + pad, y = ay + pad, s = size - 2.0 * pad;
            if (box->checked) {
                yamd_rgba accent = yamd_theme_color(&ctx->theme, YAMD_THEME_LINK);
                yamd_rgba tick;
                double th = s * 0.14;
                if (th < 1.5) th = 1.5;
                if (yamd_theme_luminance(accent) > 0.35) {
                    tick.r = 13; tick.g = 17; tick.b = 23; tick.a = 255;
                } else {
                    tick.r = 255; tick.g = 255; tick.b = 255; tick.a = 255;
                }
                if (!pdf_add_fill(ctx, x, y, s, s, accent)) return 0;
                if (!pdf_add_line(ctx, x + s * 0.23, y + s * 0.53, x + s * 0.43,
                                  y + s * 0.73, tick, th))
                    return 0;
                if (!pdf_add_line(ctx, x + s * 0.43, y + s * 0.73, x + s * 0.78,
                                  y + s * 0.30, tick, th))
                    return 0;
            } else {
                yamd_rgba border = yamd_theme_color(&ctx->theme, YAMD_THEME_TEXT_MUTED);
                yamd_rgba bg = yamd_theme_color(&ctx->theme, YAMD_THEME_BACKGROUND);
                double t = 1.2;
                if (!pdf_add_fill(ctx, x, y, s, s, border)) return 0;
                if (!pdf_add_fill(ctx, x + t, y + t, s - 2.0 * t, s - 2.0 * t, bg)) return 0;
            }
        }
    }

    for (child = box->first_child; child; child = child->next) {
        if (!pdf_walk(ctx, child, ax, ay, inner, avail - box->x, child_h1)) return 0;
    }
    return 1;
}

/* --------------------------------------------------------------------------
 * Pagination
 * -------------------------------------------------------------------------- */

static int pdf_add_break(pdf_ctx *ctx, double top) {
    if (ctx->page_count == ctx->break_cap) {
        int next = ctx->break_cap ? ctx->break_cap * 2 : 32;
        double *grown = (double *)realloc(ctx->breaks, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->breaks = grown;
        ctx->break_cap = next;
    }
    ctx->breaks[ctx->page_count++] = top;
    return 1;
}

/* ---- HTML forced page breaks (FR-IO-009) -------------------------------- */

static int pdf_html_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

static int pdf_html_ident_char(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_';
}

static int pdf_html_ci_at(const char *s, size_t len, size_t at, const char *lit) {
    size_t i;
    if (at > len) return 0;
    for (i = 0; lit[i]; i++) {
        unsigned char a, b;
        if (i >= len - at) return 0;
        a = (unsigned char)s[at + i];
        b = (unsigned char)lit[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
        if (a != b) return 0;
    }
    return 1;
}

/* Matches `<prop> : <value>` at `s[i..]`; returns 1 for before, 2 for after. */
static int pdf_html_break_prop_at(const char *s, size_t len, size_t i) {
    static const char *const k_props[] = {
        "page-break-before", "break-before", "page-break-after", "break-after"
    };
    size_t p;
    if (i > 0 && pdf_html_ident_char((unsigned char)s[i - 1])) return 0;
    for (p = 0; p < sizeof k_props / sizeof k_props[0]; p++) {
        size_t nlen = strlen(k_props[p]);
        size_t j;
        int is_before = (p < 2);
        if (!pdf_html_ci_at(s, len, i, k_props[p])) continue;
        j = i + nlen;
        while (j < len && pdf_html_space(s[j])) j++;
        if (j >= len || s[j] != ':') continue;
        j++;
        while (j < len && pdf_html_space(s[j])) j++;
        if (pdf_html_ci_at(s, len, j, "always") &&
            (j + 6 >= len || !pdf_html_ident_char((unsigned char)s[j + 6])))
            return is_before ? 1 : 2;
        if (pdf_html_ci_at(s, len, j, "page") &&
            (j + 4 >= len || !pdf_html_ident_char((unsigned char)s[j + 4])))
            return is_before ? 1 : 2;
    }
    return 0;
}

/* `<hr>` or `<div>` carrying a `page-break` class token. */
static int pdf_html_class_page_break(const char *s, size_t len) {
    size_t i = 0;
    while (i < len && pdf_html_space(s[i])) i++;
    if (i >= len || s[i] != '<') return 0;
    i++;
    if (i + 2 <= len && (s[i] == 'h' || s[i] == 'H') &&
        (s[i + 1] == 'r' || s[i + 1] == 'R') &&
        (i + 2 == len || !pdf_html_ident_char((unsigned char)s[i + 2]))) {
        i += 2;
    } else if (i + 3 <= len && (s[i] == 'd' || s[i] == 'D') &&
               (s[i + 1] == 'i' || s[i + 1] == 'I') &&
               (s[i + 2] == 'v' || s[i + 2] == 'V') &&
               (i + 3 == len || !pdf_html_ident_char((unsigned char)s[i + 3]))) {
        i += 3;
    } else {
        return 0;
    }
    while (i < len && s[i] != '>') {
        if (pdf_html_space(s[i])) {
            size_t ws = i;
            while (ws < len && pdf_html_space(s[ws])) ws++;
            if (pdf_html_ci_at(s, len, ws, "class")) {
                size_t j = ws + 5;
                while (j < len && pdf_html_space(s[j])) j++;
                if (j < len && s[j] == '=') {
                    size_t v, vend, t;
                    j++;
                    while (j < len && pdf_html_space(s[j])) j++;
                    if (j < len && (s[j] == '"' || s[j] == '\'')) {
                        char q = s[j++];
                        v = j;
                        while (j < len && s[j] != q) j++;
                        vend = j;
                    } else {
                        v = j;
                        while (j < len && !pdf_html_space(s[j]) && s[j] != '>') j++;
                        vend = j;
                    }
                    t = v;
                    while (t < vend) {
                        size_t ts;
                        while (t < vend && pdf_html_space(s[t])) t++;
                        ts = t;
                        while (t < vend && !pdf_html_space(s[t])) t++;
                        if (t - ts == 10 && pdf_html_ci_at(s, len, ts, "page-break"))
                            return 1;
                    }
                    i = j;
                    continue;
                }
            }
        }
        i++;
    }
    return 0;
}

static int pdf_html_is_page_break(const char *s, size_t len) {
    size_t i = 0;
    if (!s || len == 0) return 0;
    if (pdf_html_class_page_break(s, len)) return 1;
    while (i < len) {
        if (s[i] == '<' && len - i >= 4 && memcmp(s + i, "<!--", 4) == 0) {
            /* Ignore HTML comments so commented-out CSS never breaks pages. */
            size_t j = i + 4;
            while (j + 3 <= len && memcmp(s + j, "-->", 3) != 0) j++;
            i = (j + 3 <= len) ? j + 3 : len;
            continue;
        }
        if (pdf_html_break_prop_at(s, len, i)) return 1;
        i++;
    }
    return 0;
}

static void pdf_box_run_range(const yamd_box *box, size_t *min_s, size_t *max_s, int *any) {
    const yamd_box *c;
    if (!box) return;
    if (box->type == YAMD_BOX_RUN && box->src_end > box->src_start) {
        if (!*any || box->src_start < *min_s) *min_s = box->src_start;
        if (!*any || box->src_end > *max_s) *max_s = box->src_end;
        *any = 1;
    }
    for (c = box->first_child; c; c = c->next)
        pdf_box_run_range(c, min_s, max_s, any);
}

/* Detaches the laid-out box of an HTML block from its parent and closes the
 * vertical gap so following siblings start at the removed box's top. */
static int pdf_take_html_box(yamd_box *parent, double parent_y, size_t nstart,
                             size_t nend, double *out_top) {
    yamd_box *cur = parent->first_child, *prev = NULL;
    while (cur) {
        if (cur->type == YAMD_BOX_BLOCK && cur->first_child &&
            cur->first_child->type == YAMD_BOX_LINE) {
            size_t min_s = 0, max_s = 0;
            int any = 0;
            pdf_box_run_range(cur, &min_s, &max_s, &any);
            if (any && min_s >= nstart && max_s <= nend) {
                double ay = parent_y + cur->y;
                yamd_box *next = cur->next;
                if (next) {
                    double delta = next->y - cur->y;
                    yamd_box *s;
                    for (s = next; s; s = s->next) s->y -= delta;
                }
                if (prev)
                    prev->next = next;
                else
                    parent->first_child = next;
                if (parent->last_child == cur) parent->last_child = prev;
                parent->h = parent->last_child
                                ? parent->last_child->y + parent->last_child->h
                                : 0.0;
                cur->next = NULL;
                yamd_box_free(cur);
                *out_top = ay;
                return 1;
            }
        }
        if (cur->type != YAMD_BOX_LINE &&
            pdf_take_html_box(cur, parent_y + cur->y, nstart, nend, out_top))
            return 1;
        prev = cur;
        cur = cur->next;
    }
    return 0;
}

static int pdf_add_html_break(pdf_ctx *ctx, double top) {
    if (ctx->html_break_count == ctx->html_break_cap) {
        int next = ctx->html_break_cap ? ctx->html_break_cap * 2 : 16;
        double *grown = (double *)realloc(ctx->html_breaks, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->html_breaks = grown;
        ctx->html_break_cap = next;
    }
    ctx->html_breaks[ctx->html_break_count++] = top;
    return 1;
}

static int pdf_collect_html_breaks_walk(pdf_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    if (!node) return 1;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_HTML_BLOCK) {
            const char *lit = child->literal;
            size_t lit_len = child->literal_len;
            if (!lit || !lit_len) {
                size_t doc_len = 0;
                const char *src = yamd_md_source(ctx->md, &doc_len);
                lit = NULL;
                lit_len = 0;
                if (src && child->start < doc_len) {
                    size_t avail = doc_len - child->start;
                    lit = src + child->start;
                    lit_len = (child->end > child->start && child->end - child->start < avail)
                                  ? child->end - child->start
                                  : avail;
                }
            }
            if (lit && pdf_html_is_page_break(lit, lit_len) && ctx->column) {
                double top = 0.0;
                if (pdf_take_html_box(ctx->column, 0.0, child->start, child->end, &top)) {
                    if (!pdf_add_html_break(ctx, top)) return 0;
                }
            }
        }
        if (!pdf_collect_html_breaks_walk(ctx, child)) return 0;
    }
    return 1;
}

static int pdf_collect_html_breaks(pdf_ctx *ctx) {
    if (!ctx->md || !ctx->column) return 1;
    return pdf_collect_html_breaks_walk(ctx, yamd_md_root_const(ctx->md));
}

static int pdf_double_cmp(const void *a, const void *b) {
    double da = *(const double *)a, db = *(const double *)b;
    return (da > db) - (da < db);
}

/* Inserts HTML forced breaks into `ctx->flow` ahead of flow entries starting at
 * or after the break position (so content at the break's y moves to the new
 * page and `ctx->flow` stays sorted by `top`). */
static int pdf_merge_html_breaks(pdf_ctx *ctx) {
    pdf_flow *merged;
    int i = 0, j = 0, k = 0, count = ctx->html_break_count;
    if (count <= 0) return 1;
    if (ctx->flow_count > 100000000 - count) return 0;
    qsort(ctx->html_breaks, (size_t)count, sizeof *ctx->html_breaks, pdf_double_cmp);
    merged = (pdf_flow *)malloc((size_t)(ctx->flow_count + count) * sizeof *merged);
    if (!merged) return 0;
    while (i < ctx->flow_count || j < count) {
        if (j < count && (i >= ctx->flow_count || ctx->html_breaks[j] <= ctx->flow[i].top)) {
            merged[k].top = ctx->html_breaks[j++];
            merged[k].h = 0.0;
            merged[k].break_before = 0;
            merged[k].hard_break = 1;
        } else {
            merged[k] = ctx->flow[i++];
        }
        k++;
    }
    free(ctx->flow);
    ctx->flow = merged;
    ctx->flow_count = k;
    ctx->flow_cap = k;
    free(ctx->html_breaks);
    ctx->html_breaks = NULL;
    ctx->html_break_count = 0;
    ctx->html_break_cap = 0;
    return 1;
}

static int pdf_paginate(pdf_ctx *ctx) {
    int i, page_has_content = 0;

    ctx->break_cap = 32;
    ctx->breaks = (double *)malloc((size_t)ctx->break_cap * sizeof *ctx->breaks);
    if (!ctx->breaks) return 0;
    ctx->page_count = 1;
    ctx->breaks[0] = 0.0;
    if (!pdf_merge_html_breaks(ctx)) return 0;
    for (i = 0; i < ctx->flow_count; i++) {
        const pdf_flow *f = &ctx->flow[i];
        double top;
        if (f->hard_break) {
            /* Skip when nothing is on the current page yet or the current page
             * already starts at this position (marker at document start, or
             * adjacent markers) so no empty page is inserted. */
            if (page_has_content && f->top > ctx->breaks[ctx->page_count - 1] + 1e-6) {
                if (!pdf_add_break(ctx, f->top)) return 0;
                page_has_content = 0;
            }
            continue;
        }
        if (f->break_before && ctx->opt->page_break_before_h1 && page_has_content) {
            if (!pdf_add_break(ctx, f->top)) return 0;
            page_has_content = 0;
        }
        top = f->top - ctx->breaks[ctx->page_count - 1];
        if (page_has_content && top + f->h > ctx->content_h + 0.01) {
            if (!pdf_add_break(ctx, f->top)) return 0;
            page_has_content = 0;
            top = f->top - ctx->breaks[ctx->page_count - 1];
        }
        (void)top;
        page_has_content = 1;
        if (ctx->page_count > 100000) return 0;
    }
    return 1;
}

static int pdf_page_for(const pdf_ctx *ctx, double y) {
    int lo = 0, hi = ctx->page_count;
    /* Largest page index whose start is at or above y (clamped to the last
     * page). Binary search: this runs once per item and once per fill's first
     * page, and scanning every page made D-L emission quadratic in pages. */
    while (lo + 1 < hi) {
        int mid = lo + (hi - lo) / 2;
        if (y >= ctx->breaks[mid] - 1e-9)
            lo = mid;
        else
            hi = mid;
    }
    return lo < ctx->page_count ? lo : ctx->page_count - 1;
}

static double pdf_local_top(const pdf_ctx *ctx, int page, double y) {
    return ctx->content_top + (y - ctx->breaks[page]);
}

/* --------------------------------------------------------------------------
 * Fonts and images used by the content
 * -------------------------------------------------------------------------- */

static int pdf_font_get(pdf_ctx *ctx, const yamd_face *face) {
    int i;
    for (i = 0; i < ctx->font_count; i++) {
        if (ctx->font_list[i].face == face && !ctx->font_list[i].symbol) return i;
    }
    if (ctx->font_count == ctx->font_cap) {
        int next = ctx->font_cap ? ctx->font_cap * 2 : 8;
        pdf_font *grown = (pdf_font *)realloc(ctx->font_list, (size_t)next * sizeof *grown);
        if (!grown) return -1;
        ctx->font_list = grown;
        ctx->font_cap = next;
    }
    if (!ctx->font_list || ctx->font_count < 0 || ctx->font_count >= ctx->font_cap) return -1;
    memset(&ctx->font_list[ctx->font_count], 0, sizeof ctx->font_list[ctx->font_count]);
    ctx->font_list[ctx->font_count].face = face;
    ctx->font_list[ctx->font_count].res_no = ctx->font_count + 1;
    if (face) {
        int glyphs = yamd_face_glyph_count(face);
        if (glyphs > 0) {
            ctx->font_list[ctx->font_count].glyph_seen = (unsigned char *)calloc((size_t)glyphs, 1);
            if (!ctx->font_list[ctx->font_count].glyph_seen) return -1;
            ctx->font_list[ctx->font_count].glyph_seen_count = glyphs;
        }
    }
    ctx->font_count++;
    return ctx->font_count - 1;
}

static int pdf_font_get_symbol(pdf_ctx *ctx) {
    int i;
    for (i = 0; i < ctx->font_count; i++) {
        if (ctx->font_list[i].symbol) return i;
    }
    if (ctx->font_count == ctx->font_cap) {
        int next = ctx->font_cap ? ctx->font_cap * 2 : 8;
        pdf_font *grown = (pdf_font *)realloc(ctx->font_list, (size_t)next * sizeof *grown);
        if (!grown) return -1;
        ctx->font_list = grown;
        ctx->font_cap = next;
    }
    if (!ctx->font_list || ctx->font_count < 0 || ctx->font_count >= ctx->font_cap) return -1;
    memset(&ctx->font_list[ctx->font_count], 0, sizeof ctx->font_list[ctx->font_count]);
    ctx->font_list[ctx->font_count].symbol = 1;
    ctx->font_list[ctx->font_count].res_no = ctx->font_count + 1;
    ctx->font_count++;
    return ctx->font_count - 1;
}

static int pdf_font_note(pdf_font *font, uint32_t gid, uint32_t cp, int width) {
    if (font->glyph_seen && gid < (uint32_t)font->glyph_seen_count) {
        if (font->glyph_seen[gid]) return 1;
        font->glyph_seen[gid] = 1;
    }
    if (font->map_count == font->map_cap) {
        int next = font->map_cap ? font->map_cap * 2 : 32;
        pdf_map *grown = (pdf_map *)realloc(font->maps, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        font->maps = grown;
        font->map_cap = next;
    }
    font->maps[font->map_count].gid = gid;
    font->maps[font->map_count].cp = cp;
    font->maps[font->map_count].width = width;
    font->map_count++;
    return 1;
}

/* --------------------------------------------------------------------------
 * Page content emission
 * -------------------------------------------------------------------------- */

static int pdf_emit_fill_cmd(yamd_md_buf *b, double x, double y_top, double w, double h,
                             yamd_rgba c, double page_h) {
    double y = page_h - (y_top + h);
    char tmp[128];
    size_t n = 0;
    if (!pdf_b_fixed(tmp, sizeof tmp, &n, c.r / 255.0, 3) ||
        !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
        !pdf_b_fixed(tmp, sizeof tmp, &n, c.g / 255.0, 3) ||
        !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
        !pdf_b_fixed(tmp, sizeof tmp, &n, c.b / 255.0, 3) ||
        !pdf_b_puts(tmp, sizeof tmp, &n, " rg ") || !pdf_b_fixed(tmp, sizeof tmp, &n, x, 2) ||
        !pdf_b_puts(tmp, sizeof tmp, &n, " ") || !pdf_b_fixed(tmp, sizeof tmp, &n, y, 2) ||
        !pdf_b_puts(tmp, sizeof tmp, &n, " ") || !pdf_b_fixed(tmp, sizeof tmp, &n, w, 2) ||
        !pdf_b_puts(tmp, sizeof tmp, &n, " ") || !pdf_b_fixed(tmp, sizeof tmp, &n, h, 2) ||
        !pdf_b_puts(tmp, sizeof tmp, &n, " re f\n"))
        return 0;
    return yamd_md_buf_append(b, tmp, n);
}

static int pdf_emit_line_cmd(yamd_md_buf *b, double x0, double top0, double x1, double top1,
                             double thick, yamd_rgba c, double page_h) {
    return pdf_printf(b, "q %.2f w %.3f %.3f %.3f RG %.2f %.2f m %.2f %.2f l S Q\n", thick,
                      c.r / 255.0, c.g / 255.0, c.b / 255.0, x0, page_h - top0, x1,
                      page_h - top1);
}

static int pdf_emit_curve_cmd(yamd_md_buf *b, double x0, double top0, double c1x, double c1top,
                              double c2x, double c2top, double x1, double top1, double thick,
                              yamd_rgba c, double page_h) {
    return pdf_printf(b,
                      "q %.2f w %.3f %.3f %.3f RG %.2f %.2f m %.2f %.2f %.2f %.2f %.2f %.2f c S Q\n",
                      thick, c.r / 255.0, c.g / 255.0, c.b / 255.0, x0, page_h - top0, c1x,
                      page_h - c1top, c2x, page_h - c2top, x1, page_h - top1);
}

/* ---- Curve splitting across page breaks -------------------------------- */

typedef struct pdf_pt {
    double x, y;
} pdf_pt;

static double pdf_cubic_y(double y0, double y1, double y2, double y3, double t) {
    double u = 1.0 - t;
    return u * u * u * y0 + 3.0 * u * u * t * y1 + 3.0 * u * t * t * y2 + t * t * t * y3;
}

static void pdf_cubic_split(const pdf_pt p[4], double t, pdf_pt left[4], pdf_pt right[4]) {
    pdf_pt a[3], b[2], c;
    int i;
    for (i = 0; i < 3; i++) {
        a[i].x = p[i].x + (p[i + 1].x - p[i].x) * t;
        a[i].y = p[i].y + (p[i + 1].y - p[i].y) * t;
    }
    for (i = 0; i < 2; i++) {
        b[i].x = a[i].x + (a[i + 1].x - a[i].x) * t;
        b[i].y = a[i].y + (a[i + 1].y - a[i].y) * t;
    }
    c.x = b[0].x + (b[1].x - b[0].x) * t;
    c.y = b[0].y + (b[1].y - b[0].y) * t;
    left[0] = p[0];
    left[1] = a[0];
    left[2] = b[0];
    left[3] = c;
    right[0] = c;
    right[1] = b[1];
    right[2] = a[2];
    right[3] = p[3];
}

static double pdf_poly_eval(double a, double b, double c, double d, double t) {
    return ((a * t + b) * t + c) * t + d;
}

static void pdf_root_add(double *roots, int *count, int cap, double t) {
    int i;
    if (t <= 1e-7 || t >= 1.0 - 1e-7) return;
    for (i = 0; i < *count; i++) {
        if (fabs(roots[i] - t) < 1e-6) return;
    }
    if (*count < cap) roots[(*count)++] = t;
}

/* Parameters t in (0,1) where the cubic's y crosses `target`. The cubic is
 * split at its derivative roots first so each interval is monotonic; roots
 * are then found by bisection. */
static int pdf_curve_roots_y(double y0, double y1, double y2, double y3, double target,
                             double *roots, int cap) {
    double a = y3 - 3.0 * y2 + 3.0 * y1 - y0;
    double b = 3.0 * y0 - 6.0 * y1 + 3.0 * y2;
    double c = 3.0 * (y1 - y0);
    double d = y0;
    double crit[2], pts[4];
    int ncrit = 0, npts = 0, i, count = 0;
    double da = 3.0 * a, db = 2.0 * b, dc = c;
    if (fabs(da) < 1e-12) {
        if (fabs(db) > 1e-12) {
            double t = -dc / db;
            if (t > 1e-7 && t < 1.0 - 1e-7) crit[ncrit++] = t;
        }
    } else {
        double disc = db * db - 4.0 * da * dc;
        if (disc >= 0.0) {
            double sq = sqrt(disc);
            double t1 = (-db - sq) / (2.0 * da);
            double t2 = (-db + sq) / (2.0 * da);
            if (t2 < t1) {
                double tmp = t1;
                t1 = t2;
                t2 = tmp;
            }
            if (t1 > 1e-7 && t1 < 1.0 - 1e-7) crit[ncrit++] = t1;
            if (t2 > 1e-7 && t2 < 1.0 - 1e-7 && (ncrit == 0 || t2 > crit[0] + 1e-7))
                crit[ncrit++] = t2;
        }
    }
    pts[npts++] = 0.0;
    for (i = 0; i < ncrit; i++) pts[npts++] = crit[i];
    pts[npts++] = 1.0;
    for (i = 0; i + 1 < npts; i++) {
        double u = pts[i], v = pts[i + 1];
        double fu = pdf_poly_eval(a, b, c, d, u) - target;
        double fv = pdf_poly_eval(a, b, c, d, v) - target;
        if (fabs(fu) < 1e-9) pdf_root_add(roots, &count, cap, u);
        if (fabs(fv) < 1e-9) pdf_root_add(roots, &count, cap, v);
        if (fu * fv < 0.0) {
            double lo = u, hi = v;
            int k;
            for (k = 0; k < 64; k++) {
                double mid = (lo + hi) * 0.5;
                double fm = pdf_poly_eval(a, b, c, d, mid) - target;
                if ((fu < 0.0) == (fm < 0.0)) {
                    lo = mid;
                    fu = fm;
                } else {
                    hi = mid;
                }
            }
            pdf_root_add(roots, &count, cap, (lo + hi) * 0.5);
        }
    }
    return count;
}

static int pdf_emit_curve_on_page(pdf_ctx *ctx, const pdf_item *it, int page,
                                  const pdf_pt p[4]) {
    double base = ctx->breaks[page];
    return pdf_emit_curve_cmd(&ctx->pages[page].content, ctx->content_left + p[0].x,
                              ctx->content_top + (p[0].y - base),
                              ctx->content_left + p[1].x,
                              ctx->content_top + (p[1].y - base),
                              ctx->content_left + p[2].x,
                              ctx->content_top + (p[2].y - base),
                              ctx->content_left + p[3].x,
                              ctx->content_top + (p[3].y - base), it->thick, it->color,
                              ctx->page_h);
}

/* Emits one cubic curve item. When the curve fits on its starting page the
 * original control points are written unchanged; otherwise it is split at
 * every page boundary crossing and each piece is placed on its own page. */
static int pdf_emit_curve_item(pdf_ctx *ctx, const pdf_item *it) {
    pdf_pt orig[4];
    double miny, maxy, *roots = NULL;
    int nroots = 0, cap, k, first, last;
    orig[0].x = it->x;
    orig[0].y = it->y;
    orig[1].x = it->c1x;
    orig[1].y = it->c1y;
    orig[2].x = it->c2x;
    orig[2].y = it->c2y;
    orig[3].x = it->x2;
    orig[3].y = it->y2;
    miny = maxy = orig[0].y;
    for (k = 1; k < 4; k++) {
        if (orig[k].y < miny) miny = orig[k].y;
        if (orig[k].y > maxy) maxy = orig[k].y;
    }
    first = pdf_page_for(ctx, it->y);
    {
        double start = ctx->breaks[first];
        double end = first + 1 < ctx->page_count ? ctx->breaks[first + 1] : 1e30;
        if (miny >= start - 1e-9 && maxy < end - 1e-9)
            return pdf_emit_curve_on_page(ctx, it, first, orig);
    }
    last = pdf_page_for(ctx, maxy);
    if (last < first) last = first;
    cap = 3 * (last - first + 2);
    roots = (double *)malloc((size_t)cap * sizeof *roots);
    if (!roots) return 0;
    for (k = first + 1; k <= last && k < ctx->page_count; k++) {
        double target = ctx->breaks[k];
        if (target <= miny + 1e-9 || target >= maxy - 1e-9) continue;
        nroots += pdf_curve_roots_y(orig[0].y, orig[1].y, orig[2].y, orig[3].y, target,
                                    roots + nroots, cap - nroots);
    }
    for (k = 1; k < nroots; k++) {
        double v = roots[k];
        int j = k - 1;
        while (j >= 0 && roots[j] > v) {
            roots[j + 1] = roots[j];
            j--;
        }
        roots[j + 1] = v;
    }
    {
        double ta = 0.0;
        for (k = 0; k <= nroots; k++) {
            double tb = k < nroots ? roots[k] : 1.0;
            double mid;
            pdf_pt left[4], right[4], sub[4], drop[4];
            if (tb > ta + 1e-9) {
                int page;
                mid = pdf_cubic_y(orig[0].y, orig[1].y, orig[2].y, orig[3].y,
                                  (ta + tb) * 0.5);
                page = pdf_page_for(ctx, mid);
                pdf_cubic_split(orig, tb, left, right);
                if (ta > 1e-9) {
                    pdf_cubic_split(left, ta / tb, drop, sub);
                } else {
                    int m;
                    for (m = 0; m < 4; m++) sub[m] = left[m];
                }
                if (!pdf_emit_curve_on_page(ctx, it, page, sub)) {
                    free(roots);
                    return 0;
                }
            }
            ta = tb;
        }
    }
    free(roots);
    return 1;
}

static void pdf_put_hex4(yamd_md_buf *b, unsigned v) {
    static const char *hex = "0123456789ABCDEF";
    char out[4];
    out[0] = hex[(v >> 12) & 15u];
    out[1] = hex[(v >> 8) & 15u];
    out[2] = hex[(v >> 4) & 15u];
    out[3] = hex[v & 15u];
    (void)pdf_append(b, out, 4);
}

static void pdf_put_utf16(yamd_md_buf *b, uint32_t cp) {
    if (cp <= 0xFFFFu) {
        pdf_put_hex4(b, (unsigned)cp);
    } else {
        uint32_t v = cp - 0x10000u;
        pdf_put_hex4(b, (unsigned)(0xD800u + (v >> 10)));
        pdf_put_hex4(b, (unsigned)(0xDC00u + (v & 0x3FFu)));
    }
}

static void pdf_text_string(yamd_md_buf *out, const char *s) {
    size_t i, len;
    int ascii = 1;
    if (!s) s = "";
    len = strlen(s);
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c > 0x7E) {
            ascii = 0;
            break;
        }
    }
    if (ascii) {
        (void)pdf_puts(out, "(");
        for (i = 0; i < len; i++) {
            char c = s[i];
            if (c == '(' || c == ')' || c == '\\') (void)pdf_append(out, "\\", 1);
            (void)pdf_append(out, &c, 1);
        }
        (void)pdf_puts(out, ")");
    } else {
        size_t at = 0;
        (void)pdf_puts(out, "<FEFF");
        while (at < len) {
            uint32_t cp = 0;
            int n = yamd_utf8_decode(s, len, at, &cp);
            if (n <= 0) {
                cp = (unsigned char)s[at];
                n = 1;
            }
            pdf_put_utf16(out, cp);
            at += (size_t)n;
        }
        (void)pdf_puts(out, ">");
    }
}

static int pdf_uri_safe(const char *url) {
    size_t i = 0;
    char scheme[32];
    size_t slen = 0;
    while (url[i] && (unsigned char)url[i] <= 0x20) i++;
    while (url[i] && url[i] != ':' && url[i] != '/' && url[i] != '?' && url[i] != '#' &&
           slen + 1 < sizeof scheme) {
        scheme[slen++] = url[i++];
    }
    scheme[slen] = '\0';
    if (url[i] != ':') return 1;
    if (pdf_ascii_ieq(scheme, "javascript")) return 0;
    if (pdf_ascii_ieq(scheme, "vbscript")) return 0;
    if (pdf_ascii_ieq(scheme, "data")) return 0;
    return 1;
}

static void pdf_uri_string(yamd_md_buf *out, const char *s) {
    static const char *hex = "0123456789ABCDEF";
    size_t i;
    (void)pdf_puts(out, "(");
    for (i = 0; s && s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '(' || c == ')' || c == '\\') {
            char esc[2];
            esc[0] = '\\';
            esc[1] = (char)c;
            (void)pdf_append(out, esc, 2);
        } else if (c > 0x20 && c < 0x7F) {
            (void)pdf_append(out, &c, 1);
        } else {
            char pct[3];
            pct[0] = '%';
            pct[1] = hex[(c >> 4) & 15u];
            pct[2] = hex[c & 15u];
            (void)pdf_append(out, pct, 3);
        }
    }
    (void)pdf_puts(out, ")");
}

static int pdf_emit_text_op(pdf_ctx *ctx, yamd_md_buf *b, int font_idx, double size,
                            yamd_rgba color, double x, double y_pdf, yamd_md_buf *seg,
                            int embedded, unsigned style) {
    const pdf_font *font = &ctx->font_list[font_idx];
    int bold = (style & YAMD_FONT_BOLD) != 0;
    int italic = (style & YAMD_FONT_ITALIC) != 0;
    char tmp[192];
    size_t n = 0;
    /* Synthetic bold is fill-and-stroke text (Tr 2) with a thin outline, which
     * keeps the extracted text single; italic shears the text matrix like the
     * screen renderer's synthetic oblique. Built into a stack buffer and
     * appended in one go: this runs once per text run. */
    if (bold) {
        if (!pdf_b_puts(tmp, sizeof tmp, &n, "q ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, size * 0.05, 2) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " w 0 J BT /F") ||
            !pdf_b_u64(tmp, sizeof tmp, &n, (unsigned long long)font->res_no) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, size, 2) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " Tf ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, color.r / 255.0, 3) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, color.g / 255.0, 3) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, color.b / 255.0, 3) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " rg 2 Tr "))
            return 0;
    } else {
        if (!pdf_b_puts(tmp, sizeof tmp, &n, "BT /F") ||
            !pdf_b_u64(tmp, sizeof tmp, &n, (unsigned long long)font->res_no) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, size, 2) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " Tf ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, color.r / 255.0, 3) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, color.g / 255.0, 3) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, color.b / 255.0, 3) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " rg "))
            return 0;
    }
    if (italic) {
        if (!pdf_b_puts(tmp, sizeof tmp, &n, "1 0 0.21 1 ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, x, 2) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, y_pdf, 2) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " Tm "))
            return 0;
    } else {
        if (!pdf_b_puts(tmp, sizeof tmp, &n, "1 0 0 1 ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, x, 2) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " ") ||
            !pdf_b_fixed(tmp, sizeof tmp, &n, y_pdf, 2) ||
            !pdf_b_puts(tmp, sizeof tmp, &n, " Tm "))
            return 0;
    }
    if (!pdf_b_puts(tmp, sizeof tmp, &n, embedded ? "<" : "(")) return 0;
    if (!yamd_md_buf_append(b, tmp, n)) return 0;
    if (!pdf_append(b, seg->data ? seg->data : "", seg->len)) return 0;
    return pdf_puts(b, embedded ? (bold ? "> Tj ET Q\n" : "> Tj ET\n")
                                : (bold ? ") Tj ET Q\n" : ") Tj ET\n"));
}

/* Adobe Symbol encoding for common math and Greek characters that a document
 * font does not cover; the built-in PDF Symbol font renders them instead of a
 * question mark. */
static int pdf_symbol_code(uint32_t cp, unsigned char *out) {
    static const struct {
        uint32_t cp;
        unsigned char code;
    } k_map[] = {
        {0x0391, 0x41}, {0x0392, 0x42}, {0x03A7, 0x43}, {0x0394, 0x44}, {0x0395, 0x45},
        {0x03A6, 0x46}, {0x0393, 0x47}, {0x0397, 0x48}, {0x0399, 0x49}, {0x039A, 0x4B},
        {0x039B, 0x4C}, {0x039C, 0x4D}, {0x039D, 0x4E}, {0x039F, 0x4F}, {0x03A0, 0x50},
        {0x0398, 0x51}, {0x03A1, 0x52}, {0x03A3, 0x53}, {0x03A4, 0x54}, {0x03A5, 0x55},
        {0x03A9, 0x57}, {0x039E, 0x58}, {0x03A8, 0x59}, {0x0396, 0x5A},
        {0x03B1, 0x61}, {0x03B2, 0x62}, {0x03C7, 0x63}, {0x03B4, 0x64}, {0x03B5, 0x65},
        {0x03C6, 0x66}, {0x03B3, 0x67}, {0x03B7, 0x68}, {0x03B9, 0x69}, {0x03BA, 0x6B},
        {0x03BB, 0x6C}, {0x03BC, 0x6D}, {0x03BD, 0x6E}, {0x03BF, 0x6F}, {0x03C0, 0x70},
        {0x03B8, 0x71}, {0x03C1, 0x72}, {0x03C3, 0x73}, {0x03C4, 0x74}, {0x03C5, 0x75},
        {0x03C9, 0x77}, {0x03BE, 0x78}, {0x03C8, 0x79}, {0x03B6, 0x7A},
        {0x03D1, 0x4A}, {0x03C2, 0x56}, {0x03D5, 0x6A}, {0x03D6, 0x76}, {0x03D2, 0xA1},
        {0x2212, 0x2D}, {0x2135, 0xC0}, {0x2111, 0xC1}, {0x211C, 0xC2}, {0x2118, 0xC3},
        {0x21D1, 0xDD}, {0x21D3, 0xDF},
        {0x00B1, 0xB1}, {0x00D7, 0xB4}, {0x00F7, 0xB8}, {0x2264, 0xA3}, {0x2265, 0xB3},
        {0x2260, 0xB9}, {0x2248, 0xBB}, {0x221E, 0xA5}, {0x2192, 0xAE}, {0x2190, 0xAC},
        {0x2191, 0xAD}, {0x2193, 0xAF}, {0x2194, 0xAB}, {0x21D2, 0xDE}, {0x21D0, 0xDC},
        {0x21D4, 0xDB}, {0x2211, 0xE5}, {0x220F, 0xD5}, {0x221A, 0xD6}, {0x2202, 0xB6},
        {0x2208, 0xCE}, {0x2209, 0xCF}, {0x2229, 0xC7}, {0x222A, 0xC8}, {0x2282, 0xCC},
        {0x2283, 0xC9}, {0x2286, 0xCD}, {0x2287, 0xCA}, {0x2207, 0xD1}, {0x2220, 0xD0},
        {0x00B7, 0xD7}, {0x221D, 0xB5}, {0x2261, 0xBA}, {0x223C, 0x7E}, {0x222B, 0xF2},
        {0x2234, 0x5C}, {0x2200, 0x22}, {0x2203, 0x24}, {0x2205, 0xC6}, {0x00AC, 0xD8},
        {0x2227, 0xD9}, {0x2228, 0xDA}, {0x2032, 0xA2}, {0x2033, 0xB2}, {0x00B0, 0xB0},
        {0x22A5, 0x5E}, {0x2295, 0xC5}, {0x2297, 0xC4},
        {0x2126, 0x57}, {0x22C5, 0xD7}, {0x27E8, 0xE1}, {0x27E9, 0xF1},
        {0x2329, 0xE1}, {0x232A, 0xF1},
    };
    size_t i;
    for (i = 0; i < sizeof k_map / sizeof k_map[0]; i++) {
        if (k_map[i].cp == cp) {
            *out = k_map[i].code;
            return 1;
        }
    }
    return 0;
}

static const pdf_glyph_cache *pdf_glyph_lookup(pdf_ctx *ctx, uint32_t cp, unsigned style) {
    unsigned mono = ctx->fonts ? 0u : ((style & YAMD_FONT_MONO) ? 1u : 0u);
    unsigned slot = (cp * 2654435761u) & (PDF_GLYPH_CACHE_SIZE - 1u);
    pdf_glyph_cache *e = &ctx->glyph_cache[slot];
    if (e->used && e->cp == cp && e->mono == mono) return e;
    {
        const yamd_face *face = NULL;
        uint32_t gid = 0;
        int font_idx = -1, emb = 0;
        double advance_em;
        unsigned char out[4];
        unsigned char out_len = 0;
        if (ctx->fonts && yamd_font_chain_lookup(ctx->fonts, cp, &face, &gid) == 0 && face &&
            yamd_face_bytes_len(face) > 0 && yamd_face_has_outlines(face)) {
            int upem;
            font_idx = pdf_font_get(ctx, face);
            if (font_idx < 0) return NULL;
            emb = 1;
            upem = yamd_face_units_per_em(face);
            {
                int width = upem > 0 ? (int)((long long)yamd_face_advance(face, gid) * 1000 / upem)
                                     : 500;
                if (width < 0) width = 0;
                if (!pdf_font_note(&ctx->font_list[font_idx], gid, cp, width)) return NULL;
            }
            advance_em = yamd_font_char_advance(ctx->fonts, cp, style, 1.0);
            out[0] = (unsigned char)"0123456789ABCDEF"[(gid >> 12) & 15u];
            out[1] = (unsigned char)"0123456789ABCDEF"[(gid >> 8) & 15u];
            out[2] = (unsigned char)"0123456789ABCDEF"[(gid >> 4) & 15u];
            out[3] = (unsigned char)"0123456789ABCDEF"[gid & 15u];
            out_len = 4;
        } else {
            unsigned char symbol_byte = 0, byte;
            if (pdf_symbol_code(cp, &symbol_byte))
                font_idx = pdf_font_get_symbol(ctx);
            else
                font_idx = pdf_font_get(ctx, NULL);
            if (font_idx < 0) return NULL;
            emb = 0;
            advance_em = yamd_font_char_advance(ctx->fonts, cp, style, 1.0);
            byte = pdf_symbol_code(cp, &symbol_byte)
                       ? symbol_byte
                       : (cp < 256u ? (unsigned char)cp : (unsigned char)'?');
            if (byte == '(' || byte == ')' || byte == '\\') out[out_len++] = '\\';
            out[out_len++] = byte;
        }
        e->cp = cp;
        e->mono = mono;
        e->used = 1;
        e->font_idx = font_idx;
        e->emb = emb;
        e->advance_em = advance_em;
        memcpy(e->out, out, out_len);
        e->out_len = out_len;
    }
    return e;
}

static int pdf_emit_run(pdf_ctx *ctx, yamd_md_buf *b, const pdf_item *it, double x,
                        double baseline_top) {
    size_t at = 0;
    double pen = x;
    int cur_font = -1, cur_emb = 0;
    double seg_x = x;
    yamd_md_buf seg;
    char chunk[1024];
    size_t chunk_len = 0;
    double y_pdf = ctx->page_h - baseline_top;

    yamd_md_buf_init(&seg);
    while (at < it->text_len) {
        uint32_t cp = 0;
        int n = yamd_utf8_decode(it->text, it->text_len, at, &cp);
        const pdf_glyph_cache *e;
        if (n <= 0) {
            cp = (unsigned char)it->text[at];
            n = 1;
        }
        e = pdf_glyph_lookup(ctx, cp, it->style);
        if (!e) {
            yamd_md_buf_free(&seg);
            return 0;
        }
        if (e->font_idx != cur_font) {
            if (cur_font >= 0 && (seg.len > 0 || chunk_len > 0)) {
                if (chunk_len > 0 &&
                    !yamd_md_buf_append(&seg, chunk, chunk_len)) {
                    yamd_md_buf_free(&seg);
                    return 0;
                }
                chunk_len = 0;
                if (!pdf_emit_text_op(ctx, b, cur_font, it->size, it->color, seg_x, y_pdf, &seg,
                                      cur_emb, it->style)) {
                    yamd_md_buf_free(&seg);
                    return 0;
                }
            }
            seg.len = 0;
            cur_font = e->font_idx;
            cur_emb = e->emb;
            seg_x = pen;
        }
        if (chunk_len + e->out_len > sizeof chunk) {
            if (!yamd_md_buf_append(&seg, chunk, chunk_len)) {
                yamd_md_buf_free(&seg);
                return 0;
            }
            chunk_len = 0;
        }
        memcpy(chunk + chunk_len, e->out, e->out_len);
        chunk_len += e->out_len;
        pen += e->advance_em * it->size;
        at += (size_t)n;
    }
    if (cur_font >= 0 && (seg.len > 0 || chunk_len > 0)) {
        if (chunk_len > 0 && !yamd_md_buf_append(&seg, chunk, chunk_len)) {
            yamd_md_buf_free(&seg);
            return 0;
        }
        if (!pdf_emit_text_op(ctx, b, cur_font, it->size, it->color, seg_x, y_pdf, &seg,
                              cur_emb, it->style)) {
            yamd_md_buf_free(&seg);
            return 0;
        }
    }
    yamd_md_buf_free(&seg);
    return 1;
}

static int pdf_add_uri_annot(pdf_ctx *ctx, int page, double x0, double y0, double x1, double y1,
                             const char *url) {
    yamd_md_buf *a = &ctx->pages[page].annots;
    if (!pdf_printf(a, "<< /Type /Annot /Subtype /Link /Rect [%.2f %.2f %.2f %.2f] "
                       "/Border [0 0 0] /A << /S /URI /URI ",
                    x0, y0, x1, y1))
        return 0;
    pdf_uri_string(a, url);
    return pdf_puts(a, " >> >>\n");
}

static int pdf_add_dest_annot(pdf_ctx *ctx, int page, double x0, double y0, double x1, double y1,
                              int dest_page, double dest_y_pdf) {
    yamd_md_buf *a = &ctx->pages[page].annots;
    return pdf_printf(a,
                      "<< /Type /Annot /Subtype /Link /Rect [%.2f %.2f %.2f %.2f] "
                      "/Border [0 0 0] /Dest [%d 0 R /XYZ %.2f %.2f null] >>\n",
                      x0, y0, x1, y1, ctx->pages[dest_page].obj_page, ctx->content_left,
                      dest_y_pdf);
}

static int pdf_emit_annotations(pdf_ctx *ctx) {
    int i;
    for (i = 0; i < ctx->item_count; i++) {
        const pdf_item *it = &ctx->items[i];
        const char *url;
        int page;
        double local_top, x0, y0, x1, y1;
        if (it->kind != PDF_ITEM_RUN || !(it->style & YAMD_FONT_LINK)) continue;
        url = pdf_run_link(ctx, it->src_start, it->src_end);
        if (!url || !url[0]) continue;
        page = pdf_page_for(ctx, it->y);
        local_top = pdf_local_top(ctx, page, it->y);
        x0 = ctx->content_left + it->x;
        x1 = x0 + it->w;
        y1 = ctx->page_h - local_top;
        y0 = y1 - it->h;
        if (url[0] == '#') {
            const pdf_heading *h = pdf_find_heading(ctx, url + 1);
            int dp;
            double dy;
            if (!h) continue;
            dp = pdf_page_for(ctx, h->top);
            dy = ctx->page_h - pdf_local_top(ctx, dp, h->top);
            if (!pdf_add_dest_annot(ctx, page, x0, y0, x1, y1, dp, dy)) return 0;
        } else {
            if (!pdf_uri_safe(url)) continue;
            if (!pdf_add_uri_annot(ctx, page, x0, y0, x1, y1, url)) return 0;
        }
    }
    return 1;
}

static int pdf_emit_items(pdf_ctx *ctx) {
    int i, p;
    yamd_rgba bg = yamd_theme_color(&ctx->theme, YAMD_THEME_BACKGROUND);
    for (p = 0; p < ctx->page_count; p++) {
        if (!pdf_emit_fill_cmd(&ctx->pages[p].content, 0.0, 0.0, ctx->page_w, ctx->page_h, bg,
                               ctx->page_h))
            return 0;
    }
    for (i = 0; i < ctx->item_count; i++) {
        const pdf_item *it = &ctx->items[i];
        if (it->kind == PDF_ITEM_FILL) {
            int last = pdf_page_for(ctx, it->y + it->h - 1e-9);
            for (p = pdf_page_for(ctx, it->y); p <= last && p < ctx->page_count; p++) {
                double start = ctx->breaks[p];
                double end = p + 1 < ctx->page_count ? ctx->breaks[p + 1] : 1e30;
                double a = it->y > start ? it->y : start;
                double b = it->y + it->h < end ? it->y + it->h : end;
                if (b > a + 1e-6) {
                    double top = ctx->content_top + (a - start);
                    if (!pdf_emit_fill_cmd(&ctx->pages[p].content, ctx->content_left + it->x,
                                           top, it->w, b - a, it->color, ctx->page_h))
                        return 0;
                }
            }
        } else if (it->kind == PDF_ITEM_RUN) {
            p = pdf_page_for(ctx, it->y);
            {
                double top = pdf_local_top(ctx, p, it->y);
                if (!pdf_emit_run(ctx, &ctx->pages[p].content, it, ctx->content_left + it->x,
                                  top + it->baseline))
                    return 0;
            }
        } else if (it->kind == PDF_ITEM_IMAGE) {
            const pdf_image *img = &ctx->image_list[it->image];
            double x, y;
            p = pdf_page_for(ctx, it->y);
            if (img->res_no <= 0) continue;
            x = ctx->content_left + it->x;
            y = ctx->page_h - (pdf_local_top(ctx, p, it->y) + it->h);
            if (!pdf_printf(&ctx->pages[p].content,
                            "q %.2f 0 0 %.2f %.2f %.2f cm /Im%d Do Q\n", it->w, it->h, x, y,
                            img->res_no))
                return 0;
        } else if (it->kind == PDF_ITEM_LINE) {
            /* A tall diagram is split across pages by slice flow entries, so a
             * stroke may cross a page break; clip the segment to each page. */
            double lo_y = it->y < it->y2 ? it->y : it->y2;
            double hi_y = it->y > it->y2 ? it->y : it->y2;
            int last = pdf_page_for(ctx, hi_y);
            for (p = pdf_page_for(ctx, lo_y); p <= last && p < ctx->page_count; p++) {
                double start = ctx->breaks[p];
                double end = p + 1 < ctx->page_count ? ctx->breaks[p + 1] : 1e30;
                double t0 = 0.0, t1 = 1.0;
                double sx0, sy0, sx1, sy1;
                if (fabs(it->y2 - it->y) < 1e-9) {
                    if (it->y < start - 1e-9 || it->y >= end - 1e-9) continue;
                } else {
                    double ta = (start - it->y) / (it->y2 - it->y);
                    double tb = (end - it->y) / (it->y2 - it->y);
                    double tmp;
                    if (ta > tb) {
                        tmp = ta;
                        ta = tb;
                        tb = tmp;
                    }
                    if (ta > t0) t0 = ta;
                    if (tb < t1) t1 = tb;
                    if (t1 <= t0 + 1e-9) continue;
                }
                sx0 = it->x + (it->x2 - it->x) * t0;
                sy0 = it->y + (it->y2 - it->y) * t0;
                sx1 = it->x + (it->x2 - it->x) * t1;
                sy1 = it->y + (it->y2 - it->y) * t1;
                if (!pdf_emit_line_cmd(&ctx->pages[p].content, ctx->content_left + sx0,
                                       ctx->content_top + (sy0 - start), ctx->content_left + sx1,
                                       ctx->content_top + (sy1 - start), it->thick, it->color,
                                       ctx->page_h))
                    return 0;
            }
        } else if (it->kind == PDF_ITEM_CURVE) {
            if (!pdf_emit_curve_item(ctx, it)) return 0;
        }
    }
    return pdf_emit_annotations(ctx);
}

static void pdf_expand_template(const char *tpl, const char *title, int page, int pages,
                                yamd_md_buf *out) {
    size_t i = 0, len;
    if (!tpl) return;
    len = strlen(tpl);
    while (i < len) {
        if (strncmp(tpl + i, "{title}", 7) == 0) {
            (void)pdf_puts(out, title ? title : "");
            i += 7;
        } else if (strncmp(tpl + i, "{page}", 6) == 0) {
            (void)pdf_printf(out, "%d", page);
            i += 6;
        } else if (strncmp(tpl + i, "{pages}", 7) == 0) {
            (void)pdf_printf(out, "%d", pages);
            i += 7;
        } else {
            (void)pdf_append(out, tpl + i, 1);
            i++;
        }
    }
}

static void pdf_put_literal_ascii(yamd_md_buf *out, const char *s) {
    size_t i;
    (void)pdf_puts(out, "(");
    for (i = 0; s && s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '(' || c == ')' || c == '\\') (void)pdf_puts(out, "\\");
        if (c < 0x20 || c > 0x7E)
            c = '?';
        (void)pdf_append(out, &c, 1);
    }
    (void)pdf_puts(out, ")");
}

static int pdf_emit_header_footer(pdf_ctx *ctx) {
    int p, helv;
    const char *title = ctx->opt->title && ctx->opt->title[0] ? ctx->opt->title : "Document";
    if ((!ctx->opt->header || !ctx->opt->header[0]) &&
        (!ctx->opt->footer || !ctx->opt->footer[0]))
        return 1;
    helv = pdf_font_get(ctx, NULL);
    if (helv < 0) return 0;
    for (p = 0; p < ctx->page_count; p++) {
        yamd_md_buf text;
        yamd_md_buf_init(&text);
        if (ctx->opt->header && ctx->opt->header[0]) {
            pdf_expand_template(ctx->opt->header, title, p + 1, ctx->page_count, &text);
            if (text.len > 0) {
                double baseline_top = ctx->margin[0] * 0.5 + 3.0;
                double y = ctx->page_h - baseline_top;
                yamd_md_buf seg;
                yamd_md_buf_init(&seg);
                pdf_put_literal_ascii(&seg, text.data ? text.data : "");
                if (!pdf_printf(&ctx->pages[p].content,
                                "BT /F%d 9.00 Tf 0.400 0.400 0.400 rg 1 0 0 1 %.2f %.2f Tm ",
                                ctx->font_list[helv].res_no, ctx->content_left, y) ||
                    !pdf_append(&ctx->pages[p].content, seg.data, seg.len) ||
                    !pdf_puts(&ctx->pages[p].content, " Tj ET\n")) {
                    yamd_md_buf_free(&seg);
                    yamd_md_buf_free(&text);
                    return 0;
                }
                yamd_md_buf_free(&seg);
            }
            text.len = 0;
        }
        if (ctx->opt->footer && ctx->opt->footer[0]) {
            pdf_expand_template(ctx->opt->footer, title, p + 1, ctx->page_count, &text);
            if (text.len > 0) {
                double baseline_top = ctx->page_h - ctx->margin[2] * 0.5 + 3.0;
                double y = ctx->page_h - baseline_top;
                yamd_md_buf seg;
                yamd_md_buf_init(&seg);
                pdf_put_literal_ascii(&seg, text.data ? text.data : "");
                if (!pdf_printf(&ctx->pages[p].content,
                                "BT /F%d 9.00 Tf 0.400 0.400 0.400 rg 1 0 0 1 %.2f %.2f Tm ",
                                ctx->font_list[helv].res_no, ctx->content_left, y) ||
                    !pdf_append(&ctx->pages[p].content, seg.data, seg.len) ||
                    !pdf_puts(&ctx->pages[p].content, " Tj ET\n")) {
                    yamd_md_buf_free(&seg);
                    yamd_md_buf_free(&text);
                    return 0;
                }
                yamd_md_buf_free(&seg);
            }
        }
        yamd_md_buf_free(&text);
    }
    return 1;
}

/* --------------------------------------------------------------------------
 * Writing PDF objects
 * -------------------------------------------------------------------------- */

static int pdf_write_stream(pdf_doc *doc, int id, const void *data, size_t len,
                            const char *extra_dict) {
    yamd_md_buf b;
    int ok;
    yamd_md_buf_init(&b);
    ok = pdf_printf(&b, "<< /Length %lu", (unsigned long)len);
    if (ok && extra_dict && extra_dict[0]) ok = pdf_puts(&b, extra_dict);
    if (ok) ok = pdf_puts(&b, " >>\nstream\n");
    if (ok && len) ok = pdf_append(&b, data, len);
    if (ok) ok = pdf_puts(&b, "\nendstream");
    if (!ok) {
        yamd_md_buf_free(&b);
        return 0;
    }
    return pdf_set_buf(doc, id, &b);
}

/* --------------------------------------------------------------------------
 * TrueType subsetting and image compression for FontFile2 / Image XObjects
 * -------------------------------------------------------------------------- */

static uint16_t pdf_rd_u16(const unsigned char *p) {
    return (uint16_t)(((unsigned)p[0] << 8) | (unsigned)p[1]);
}

static uint32_t pdf_rd_u32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void pdf_wr_u16(unsigned char *p, uint16_t v) {
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

static void pdf_wr_u32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static int pdf_sfnt_table(const unsigned char *src, size_t srclen, unsigned num_tables,
                          const char tag[4], size_t *out_off, size_t *out_len) {
    unsigned i;
    for (i = 0; i < num_tables; i++) {
        size_t rec = 12u + (size_t)i * 16u;
        uint32_t off, n;
        if (rec + 16u > srclen) return 0;
        if (memcmp(src + rec, tag, 4) != 0) continue;
        off = pdf_rd_u32(src + rec + 8);
        n = pdf_rd_u32(src + rec + 12);
        if ((size_t)off > srclen || (size_t)n > srclen - (size_t)off) return 0;
        *out_off = (size_t)off;
        *out_len = (size_t)n;
        return 1;
    }
    return 0;
}

static uint32_t pdf_sfnt_checksum(const unsigned char *data, size_t len) {
    uint32_t sum = 0;
    size_t i = 0;
    for (; i + 4 <= len; i += 4) sum += pdf_rd_u32(data + i);
    if (i < len) {
        unsigned char tail[4] = {0, 0, 0, 0};
        size_t k;
        for (k = 0; i + k < len && k < 4; k++) tail[k] = data[i + k];
        sum += pdf_rd_u32(tail);
    }
    return sum;
}

struct pdf_cmap_pair { uint32_t cp, gid; };

static int pdf_cmap_pair_cmp(const void *a, const void *b) {
    uint32_t ca = ((const struct pdf_cmap_pair *)a)->cp;
    uint32_t cb = ((const struct pdf_cmap_pair *)b)->cp;
    return ca < cb ? -1 : (ca > cb ? 1 : 0);
}

/* Compact cmap format 12 covering the used codepoint->gid mappings so the
 * embedded TrueType font is complete for FreeType and strict sfnt loaders. */
static unsigned char *pdf_build_cmap12(const pdf_font *f, uint32_t num_glyphs, size_t *out_len) {
    struct pdf_cmap_pair *pairs;
    unsigned char *buf = NULL;
    size_t i, count = 0, gcount = 0, start_idx = 0;
    if (f->map_count <= 0) return NULL;
    pairs = (struct pdf_cmap_pair *)malloc((size_t)f->map_count * sizeof(*pairs));
    if (!pairs) return NULL;
    for (i = 0; i < (size_t)f->map_count; i++) {
        uint32_t cp = f->maps[i].cp, gid = f->maps[i].gid;
        if (cp == 0 || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu) || gid >= num_glyphs) continue;
        pairs[count].cp = cp;
        pairs[count].gid = gid;
        count++;
    }
    if (count == 0) { free(pairs); return NULL; }
    qsort(pairs, count, sizeof(*pairs), pdf_cmap_pair_cmp);
    /* Deduplicate cps and build group boundaries in place: reuse pairs to hold
     * (start_cp, end_cp, start_gid) triplets is not wide enough, so count groups
     * and emit directly into a malloc'd max-size buffer. */
    buf = (unsigned char *)calloc(20u + 16u + count * 12u, 1);
    if (!buf) { free(pairs); return NULL; }
    for (i = 1; i < count; i++) {
        if (pairs[i].cp == pairs[i - 1].cp) pairs[i].cp = 0; /* mark duplicate */
    }
    /* Compact deduplicated pairs */
    {
        size_t w = 0;
        for (i = 0; i < count; i++) {
            if (pairs[i].cp == 0) continue;
            pairs[w++] = pairs[i];
        }
        count = w;
    }
    for (i = 1; i < count; i++) {
        if (pairs[i].cp == pairs[i - 1].cp + 1u && pairs[i].gid == pairs[i - 1].gid + 1u) continue;
        gcount++;
    }
    gcount++;
    pdf_wr_u16(buf, 0);
    pdf_wr_u16(buf + 2, 2); /* two encoding records share one format-12 subtable */
    /* record 0: platform 3 (Microsoft), encoding 10 (UCS-4); offset 20 */
    pdf_wr_u16(buf + 4, 3);
    pdf_wr_u16(buf + 6, 10);
    pdf_wr_u32(buf + 8, 20u);
    /* record 1: platform 0 (Unicode), encoding 4 (BMP+SMP); offset 20 */
    pdf_wr_u16(buf + 12, 0);
    pdf_wr_u16(buf + 14, 4);
    pdf_wr_u32(buf + 16, 20u);

    {
        unsigned char *sub = buf + 20u;
        pdf_wr_u16(sub, 12);
        pdf_wr_u16(sub + 2, 0);
        pdf_wr_u32(sub + 4, (uint32_t)(16u + gcount * 12u));
        pdf_wr_u32(sub + 8, 0);
        pdf_wr_u32(sub + 12, (uint32_t)gcount);
        {
            size_t gpos = 0;
            for (i = 1; i <= count; i++) {
                if (i < count && pairs[i].cp == pairs[i - 1].cp + 1u &&
                    pairs[i].gid == pairs[i - 1].gid + 1u) continue;
                        pdf_wr_u32(sub + 16u + gpos * 12u, pairs[start_idx].cp);
                pdf_wr_u32(sub + 20u + gpos * 12u, pairs[i - 1].cp);
                pdf_wr_u32(sub + 24u + gpos * 12u, pairs[start_idx].gid);
                gpos++;
                start_idx = i;
            }
        }
    }
    free(pairs);
    *out_len = 20u + 16u + gcount * 12u;
    return buf;
}

/* Builds a standalone TrueType font containing only `used` glyph ids (plus
 * their composite components), keeping original GID numbers unchanged so
 * Identity-H text strings, /W widths and ToUnicode mappings stay valid.
 * Returns 1 on success with a malloc'd buffer in *out. */
static int pdf_subset_font(const yamd_face *face, const pdf_font *f, unsigned char **out,
                           size_t *out_len) {
    const unsigned char *src = yamd_face_bytes(face);
    size_t srclen = yamd_face_bytes_len(face);
    unsigned num_tables;
    size_t head_off = 0, head_len = 0, maxp_off = 0, maxp_len = 0;
    size_t hhea_off = 0, hhea_len = 0, hmtx_off = 0, hmtx_len = 0;
    size_t loca_off = 0, loca_len = 0, glyf_off = 0, glyf_len = 0;
    size_t name_off = 0, name_len = 0, post_off = 0, post_len = 0;
    uint32_t num_glyphs = 0, i;
    int loc_fmt = 0;
    uint32_t *orig_off = NULL;
    uint32_t *new_loca = NULL;
    uint32_t *queue = NULL;
    unsigned char *used = NULL, *done = NULL;
    size_t qhead = 0, qtail = 0;
    yamd_md_buf new_glyf;
    unsigned char *loca_bytes = NULL;
    size_t loca_bytes_len = 0;
    unsigned char *cmap_bytes = NULL;
    size_t cmap_bytes_len = 0;
    unsigned char head_buf[64];
    unsigned char post_buf[32];
    int loc_fmt_out = 1;
    struct {
        const char *tag;
        const unsigned char *data;
        size_t len;
    } tabs[9];
    unsigned nt = 0;
    int ok = 0;
    unsigned char *file_buf = NULL;
    size_t file_len = 0, cursor;
    unsigned j;

    memset(&new_glyf, 0, sizeof new_glyf);
    yamd_md_buf_init(&new_glyf);
    *out = NULL;
    *out_len = 0;
    if (!src || srclen < 12) return 0;
    num_tables = pdf_rd_u16(src + 4);
    if (num_tables == 0 || num_tables > 512u || 12u + (size_t)num_tables * 16u > srclen) return 0;
    if (!pdf_sfnt_table(src, srclen, num_tables, "head", &head_off, &head_len) || head_len < 54u)
        return 0;
    if (!pdf_sfnt_table(src, srclen, num_tables, "maxp", &maxp_off, &maxp_len) || maxp_len < 6u)
        return 0;
    if (!pdf_sfnt_table(src, srclen, num_tables, "hhea", &hhea_off, &hhea_len) || hhea_len < 36u)
        return 0;
    if (!pdf_sfnt_table(src, srclen, num_tables, "hmtx", &hmtx_off, &hmtx_len) || hmtx_len < 4u)
        return 0;
    if (!pdf_sfnt_table(src, srclen, num_tables, "loca", &loca_off, &loca_len) ||
        !pdf_sfnt_table(src, srclen, num_tables, "glyf", &glyf_off, &glyf_len))
        return 0;
    (void)pdf_sfnt_table(src, srclen, num_tables, "name", &name_off, &name_len);
    (void)pdf_sfnt_table(src, srclen, num_tables, "post", &post_off, &post_len);

    num_glyphs = pdf_rd_u16(src + maxp_off + 4);
    loc_fmt = (int)(int16_t)pdf_rd_u16(src + head_off + 50);
    if (num_glyphs == 0 || (loc_fmt != 0 && loc_fmt != 1)) return 0;
    if (loc_fmt == 0) {
        if (loca_len < (size_t)(num_glyphs + 1u) * 2u) return 0;
    } else {
        if (loca_len < (size_t)(num_glyphs + 1u) * 4u) return 0;
    }

    orig_off = (uint32_t *)malloc((size_t)(num_glyphs + 1u) * sizeof(uint32_t));
    new_loca = (uint32_t *)malloc((size_t)(num_glyphs + 1u) * sizeof(uint32_t));
    queue = (uint32_t *)malloc((size_t)(num_glyphs + 1u) * sizeof(uint32_t));
    used = (unsigned char *)calloc((size_t)num_glyphs + 1u, 1);
    done = (unsigned char *)calloc((size_t)num_glyphs + 1u, 1);
    if (!orig_off || !new_loca || !queue || !used || !done) goto done_cleanup;

    for (i = 0; i <= num_glyphs; i++) {
        uint32_t v = loc_fmt == 0 ? (uint32_t)pdf_rd_u16(src + loca_off + i * 2u) * 2u
                                  : pdf_rd_u32(src + loca_off + i * 4u);
        if (v > glyf_len) goto done_cleanup;
        orig_off[i] = v;
    }
    for (i = 1; i <= num_glyphs; i++) {
        if (orig_off[i] < orig_off[i - 1]) goto done_cleanup;
    }

    used[0] = 1;
    queue[qtail++] = 0;
    for (j = 0; j < (unsigned)f->map_count; j++) {
        uint32_t gid = f->maps[j].gid;
        if (gid < num_glyphs && !used[gid]) {
            used[gid] = 1;
            queue[qtail++] = gid;
        }
    }

    /* Composite glyphs reference component glyph indices in glyf; keep them. */
    while (qhead < qtail) {
        uint32_t g = queue[qhead++];
        size_t s, e, p;
        int ncont;
        if (done[g]) continue;
        done[g] = 1;
        s = orig_off[g];
        e = orig_off[g + 1];
        if (e <= s) continue;
        if (e - s < 10u) continue;
        ncont = (int)(int16_t)pdf_rd_u16(src + glyf_off + s);
        if (ncont >= 0) continue;
        p = s + 10u;
        for (;;) {
            unsigned flags;
            uint32_t comp;
            size_t need = 4u;
            if (p + 4u > e) goto done_cleanup;
            flags = pdf_rd_u16(src + glyf_off + p);
            comp = pdf_rd_u16(src + glyf_off + p + 2u);
            p += 4u;
            if (comp < num_glyphs && !used[comp]) {
                used[comp] = 1;
                if (qtail > num_glyphs) goto done_cleanup;
                queue[qtail++] = comp;
            }
            need = (flags & 0x0001u) ? 4u : 2u; /* ARG_1_AND_2_ARE_WORDS */
            if (flags & 0x0008u) need += 2u;      /* WE_HAVE_A_SCALE */
            else if (flags & 0x0040u) need += 4u; /* X_AND_Y_SCALE */
            else if (flags & 0x0080u) need += 8u; /* TWO_BY_TWO */
            if (p + need > e) goto done_cleanup;
            p += need;
            if (!(flags & 0x0020u)) break; /* MORE_COMPONENTS */
        }
    }

    for (i = 0; i < num_glyphs; i++) {
        size_t s = orig_off[i], e = orig_off[i + 1];
        if (new_glyf.len > 0x7FFFFFFFu - (e - s) - 4u) goto done_cleanup;
        new_loca[i] = (uint32_t)new_glyf.len;
        if (used[i] && e > s) {
            if (!pdf_append(&new_glyf, src + glyf_off + s, e - s)) goto done_cleanup;
            if (new_glyf.len & 1u) {
                char zero = 0;
                if (!pdf_append(&new_glyf, &zero, 1)) goto done_cleanup;
            }
        }
    }
    new_loca[num_glyphs] = (uint32_t)new_glyf.len;
    loc_fmt_out = new_loca[num_glyphs] <= 131070u ? 0 : 1;
    loca_bytes_len = (size_t)(num_glyphs + 1u) * (loc_fmt_out == 0 ? 2u : 4u);
    loca_bytes = (unsigned char *)calloc(loca_bytes_len ? loca_bytes_len : 4u, 1);
    if (!loca_bytes) goto done_cleanup;
    for (i = 0; i <= num_glyphs; i++) {
        if (loc_fmt_out == 0) pdf_wr_u16(loca_bytes + (size_t)i * 2u, (uint16_t)(new_loca[i] / 2u));
        else pdf_wr_u32(loca_bytes + (size_t)i * 4u, new_loca[i]);
    }

    cmap_bytes = pdf_build_cmap12(f, num_glyphs, &cmap_bytes_len);
    if (!cmap_bytes) goto done_cleanup;

    memset(head_buf, 0, sizeof head_buf);
    memcpy(head_buf, src + head_off, 54);
    pdf_wr_u32(head_buf + 8, 0); /* checkSumAdjustment filled after assembly */
    pdf_wr_u16(head_buf + 50, (uint16_t)loc_fmt_out);

    memset(post_buf, 0, sizeof post_buf);
    pdf_wr_u32(post_buf, 0x00030000u); /* format 3: no glyph names */
    if (post_len >= 32u) memcpy(post_buf + 4, src + post_off + 4, 4); /* italicAngle */
    pdf_wr_u16(post_buf + 8, (uint16_t)(int16_t)-75);
    pdf_wr_u16(post_buf + 10, 50);

    tabs[nt].tag = "cmap"; tabs[nt].data = cmap_bytes; tabs[nt].len = cmap_bytes_len; nt++;
    tabs[nt].tag = "glyf"; tabs[nt].data = (const unsigned char *)(new_glyf.data ? new_glyf.data : "");
    tabs[nt].len = new_glyf.len; nt++;
    tabs[nt].tag = "head"; tabs[nt].data = head_buf; tabs[nt].len = 54; nt++;
    tabs[nt].tag = "hhea"; tabs[nt].data = src + hhea_off; tabs[nt].len = hhea_len; nt++;
    tabs[nt].tag = "hmtx"; tabs[nt].data = src + hmtx_off; tabs[nt].len = hmtx_len; nt++;
    tabs[nt].tag = "loca"; tabs[nt].data = loca_bytes; tabs[nt].len = loca_bytes_len; nt++;
    tabs[nt].tag = "maxp"; tabs[nt].data = src + maxp_off; tabs[nt].len = maxp_len; nt++;
    if (name_len > 0) {
        tabs[nt].tag = "name"; tabs[nt].data = src + name_off; tabs[nt].len = name_len;
        nt++;
    }
    tabs[nt].tag = "post"; tabs[nt].data = post_buf; tabs[nt].len = 32; nt++;

    cursor = (12u + (size_t)nt * 16u + 3u) & ~(size_t)3u;
    for (j = 0; j < nt; j++) {
        cursor = (cursor + tabs[j].len + 3u) & ~(size_t)3u;
    }
    file_len = cursor;
    file_buf = (unsigned char *)calloc(file_len, 1);
    if (!file_buf) goto done_cleanup;

    pdf_wr_u32(file_buf, 0x00010000u);
    pdf_wr_u16(file_buf + 4, (uint16_t)nt);
    {
        unsigned maxpow = 1, selector = 0;
        while (maxpow * 2u <= nt) { maxpow *= 2u; selector++; }
        pdf_wr_u16(file_buf + 6, (uint16_t)(maxpow * 16u));
        pdf_wr_u16(file_buf + 8, (uint16_t)selector);
        pdf_wr_u16(file_buf + 10, (uint16_t)(nt * 16u - maxpow * 16u));
    }
    cursor = (12u + (size_t)nt * 16u + 3u) & ~(size_t)3u;
    for (j = 0; j < nt; j++) {
        size_t rec = 12u + (size_t)j * 16u;
        memcpy(file_buf + rec, tabs[j].tag, 4);
        pdf_wr_u32(file_buf + rec + 4, pdf_sfnt_checksum(tabs[j].data, tabs[j].len));
        pdf_wr_u32(file_buf + rec + 8, (uint32_t)cursor);
        pdf_wr_u32(file_buf + rec + 12, (uint32_t)tabs[j].len);
        memcpy(file_buf + cursor, tabs[j].data, tabs[j].len);
        cursor = (cursor + tabs[j].len + 3u) & ~(size_t)3u;
    }
    /* find head offset in written directory to set checkSumAdjustment */
    for (j = 0; j < nt; j++) {
        size_t rec = 12u + (size_t)j * 16u;
        if (memcmp(file_buf + rec, "head", 4) == 0) {
            size_t ho = pdf_rd_u32(file_buf + rec + 8);
            uint32_t total_sum;
            pdf_wr_u32(file_buf + ho + 8, 0);
            total_sum = pdf_sfnt_checksum(file_buf, file_len);
            pdf_wr_u32(file_buf + ho + 8, 0xB1B0AFBAu - total_sum);
            break;
        }
    }

    *out = file_buf;
    *out_len = file_len;
    file_buf = NULL;
    ok = 1;

done_cleanup:
    free(file_buf);
    free(orig_off);
    free(new_loca);
    free(queue);
    free(used);
    free(done);
    free(loca_bytes);
    free(cmap_bytes);
    yamd_md_buf_free(&new_glyf);
    return ok;
}

static unsigned char *pdf_downsample_rgb(const unsigned char *src, int w, int h,
                                         int *tw_out, int *th_out, double max_disp_w,
                                         double max_disp_h) {
    double s = 1.0, sx, sy;
    int tw, th, x, y;
    unsigned char *dst;
    if (max_disp_w > 0.0 && max_disp_h > 0.0 && w > 0 && h > 0) {
        sx = (max_disp_w * PDF_IMAGE_DPI / 72.0) / (double)w;
        sy = (max_disp_h * PDF_IMAGE_DPI / 72.0) / (double)h;
        s = sx < sy ? sx : sy;
        if (s > 1.0) s = 1.0;
    }
    if (s >= 0.95) {
        *tw_out = w;
        *th_out = h;
        return NULL;
    }
    tw = (int)((double)w * s + 0.5);
    th = (int)((double)h * s + 0.5);
    if (tw < 1) tw = 1;
    if (th < 1) th = 1;
    dst = (unsigned char *)malloc((size_t)tw * (size_t)th * 3u);
    if (!dst) {
        *tw_out = w;
        *th_out = h;
        return NULL;
    }
    for (y = 0; y < th; y++) {
        double fy = (((double)y + 0.5) * (double)h / (double)th) - 0.5;
        int y0 = (int)floor(fy);
        double wy = fy - (double)y0;
        int y1;
        if (y0 < 0) y0 = 0;
        if (y0 >= h) y0 = h - 1;
        y1 = y0 + 1 < h ? y0 + 1 : h - 1;
        for (x = 0; x < tw; x++) {
            double fx = (((double)x + 0.5) * (double)w / (double)tw) - 0.5;
            int x0 = (int)floor(fx);
            double wx = fx - (double)x0;
            int x1, c;
            const unsigned char *p00, *p10, *p01, *p11;
            unsigned char *o = dst + ((size_t)y * (size_t)tw + (size_t)x) * 3u;
            if (x0 < 0) x0 = 0;
            if (x0 >= w) x0 = w - 1;
            x1 = x0 + 1 < w ? x0 + 1 : w - 1;
            p00 = src + ((size_t)y0 * (size_t)w + (size_t)x0) * 3u;
            p10 = src + ((size_t)y0 * (size_t)w + (size_t)x1) * 3u;
            p01 = src + ((size_t)y1 * (size_t)w + (size_t)x0) * 3u;
            p11 = src + ((size_t)y1 * (size_t)w + (size_t)x1) * 3u;
            for (c = 0; c < 3; c++) {
                double v0 = (double)p00[c] * (1.0 - wx) + (double)p10[c] * wx;
                double v1 = (double)p01[c] * (1.0 - wx) + (double)p11[c] * wx;
                int v = (int)(v0 * (1.0 - wy) + v1 * wy + 0.5);
                o[c] = (unsigned char)(v < 0 ? 0 : (v > 255 ? 255 : v));
            }
        }
    }
    *tw_out = tw;
    *th_out = th;
    return dst;
}

static int pdf_write_fonts(pdf_ctx *ctx) {
    int i;
    for (i = 0; i < ctx->font_count; i++) {
        pdf_font *f = &ctx->font_list[i];
        if (!f->face) {
            f->obj_font = pdf_reserve(&ctx->doc);
            if (!f->obj_font) return 0;
            if (!pdf_set_str(&ctx->doc, f->obj_font,
                             f->symbol ? "<< /Type /Font /Subtype /Type1 /BaseFont /Symbol >>"
                                       : "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica "
                                         "/Encoding /WinAnsiEncoding >>"))
                return 0;
        } else {
            yamd_md_buf b;
            const unsigned char *bytes = yamd_face_bytes(f->face);
            size_t blen = yamd_face_bytes_len(f->face);
            int upem = yamd_face_units_per_em(f->face);
            int asc, desc, cap;
            int j;

            f->obj_font = pdf_reserve(&ctx->doc);
            f->obj_cid = pdf_reserve(&ctx->doc);
            f->obj_desc = pdf_reserve(&ctx->doc);
            f->obj_file = pdf_reserve(&ctx->doc);
            f->obj_tounicode = pdf_reserve(&ctx->doc);
            if (!f->obj_font || !f->obj_cid || !f->obj_desc || !f->obj_file || !f->obj_tounicode)
                return 0;
            if (upem <= 0) upem = 1000;
            asc = (int)((long long)yamd_face_ascent(f->face) * 1000 / upem);
            desc = (int)((long long)yamd_face_descent(f->face) * 1000 / upem);
            if (desc < 0) desc = -desc;
            cap = asc > 0 ? asc : 700;

            yamd_md_buf_init(&b);
            if (!pdf_printf(&b,
                            "<< /Type /Font /Subtype /Type0 /BaseFont /YamdFont%d "
                            "/Encoding /Identity-H /DescendantFonts [%d 0 R] "
                            "/ToUnicode %d 0 R >>",
                            f->res_no, f->obj_cid, f->obj_tounicode)) {
                yamd_md_buf_free(&b);
                return 0;
            }
            if (!pdf_set_buf(&ctx->doc, f->obj_font, &b)) return 0;

            yamd_md_buf_init(&b);
            if (!pdf_printf(&b,
                            "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /YamdFont%d "
                            "/CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) "
                            "/Supplement 0 >> /FontDescriptor %d 0 R /DW 1000 /W [",
                            f->res_no, f->obj_desc)) {
                yamd_md_buf_free(&b);
                return 0;
            }
            for (j = 0; j < f->map_count; j++) {
                if (!pdf_printf(&b, "%lu [%d] ", (unsigned long)f->maps[j].gid,
                                f->maps[j].width)) {
                    yamd_md_buf_free(&b);
                    return 0;
                }
            }
            if (!pdf_puts(&b, "] /CIDToGIDMap /Identity >>")) {
                yamd_md_buf_free(&b);
                return 0;
            }
            if (!pdf_set_buf(&ctx->doc, f->obj_cid, &b)) return 0;

            yamd_md_buf_init(&b);
            if (!pdf_printf(&b,
                            "<< /Type /FontDescriptor /FontName /YamdFont%d /Flags 4 "
                            "/FontBBox [-1000 -1000 3000 3000] /ItalicAngle 0 /Ascent %d "
                            "/Descent -%d /CapHeight %d /StemV 80 /FontFile2 %d 0 R >>",
                            f->res_no, asc, desc, cap, f->obj_file)) {
                yamd_md_buf_free(&b);
                return 0;
            }
            if (!pdf_set_buf(&ctx->doc, f->obj_desc, &b)) return 0;

            {
                char extra[80];
                unsigned char *sub = NULL, *packed = NULL;
                size_t sub_len = 0, packed_len = 0;
                const void *payload = bytes;
                size_t payload_len = blen;
                const char *filter = NULL;

                if (pdf_subset_font(f->face, f, &sub, &sub_len)) {
                    payload = sub;
                    payload_len = sub_len;
                }
                if (yamd_zlib_compress(payload, payload_len, PDF_CONTENT_COMPRESS_EFFORT,
                                      &packed, &packed_len) == 0 &&
                    packed_len < payload_len) {
                    filter = " /Filter /FlateDecode";
                    snprintf(extra, sizeof extra, " /Length1 %lu%s",
                             (unsigned long)payload_len, filter);
                    if (!pdf_write_stream(&ctx->doc, f->obj_file, packed, packed_len, extra)) {
                        free(packed);
                        free(sub);
                        return 0;
                    }
                    free(packed);
                    free(sub);
                } else {
                    free(packed);
                    snprintf(extra, sizeof extra, " /Length1 %lu", (unsigned long)payload_len);
                    if (!pdf_write_stream(&ctx->doc, f->obj_file, payload, payload_len, extra)) {
                        free(sub);
                        return 0;
                    }
                    free(sub);
                }
            }

            yamd_md_buf_init(&b);
            if (!pdf_puts(&b,
                          "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
                          "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> "
                          "def\n/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n"
                          "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n")) {
                yamd_md_buf_free(&b);
                return 0;
            }
            for (j = 0; j < f->map_count; j += 100) {
                int end = j + 100 < f->map_count ? j + 100 : f->map_count;
                int k;
                if (!pdf_printf(&b, "%d beginbfchar\n", end - j)) {
                    yamd_md_buf_free(&b);
                    return 0;
                }
                for (k = j; k < end; k++) {
                    if (!pdf_puts(&b, "<")) {
                        yamd_md_buf_free(&b);
                        return 0;
                    }
                    pdf_put_hex4(&b, (unsigned)(f->maps[k].gid & 0xFFFFu));
                    if (!pdf_puts(&b, "> <")) {
                        yamd_md_buf_free(&b);
                        return 0;
                    }
                    pdf_put_utf16(&b, f->maps[k].cp);
                    if (!pdf_puts(&b, ">\n")) {
                        yamd_md_buf_free(&b);
                        return 0;
                    }
                }
                if (!pdf_puts(&b, "endbfchar\n")) {
                    yamd_md_buf_free(&b);
                    return 0;
                }
            }
            if (!pdf_puts(&b,
                          "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n")) {
                yamd_md_buf_free(&b);
                return 0;
            }
            {
                int tu = f->obj_tounicode;
                if (!pdf_write_stream(&ctx->doc, tu, b.data, b.len, NULL)) {
                    yamd_md_buf_free(&b);
                    return 0;
                }
                yamd_md_buf_free(&b);
            }
        }
    }
    return 1;
}

static int pdf_write_images(pdf_ctx *ctx) {
    int i;
    for (i = 0; i < ctx->image_count; i++) {
        pdf_image *img = &ctx->image_list[i];
        int id, w, h;
        char extra[224];
        unsigned char *scaled = NULL, *flated = NULL, *jpeg = NULL, *rgba = NULL;
        const unsigned char *rgb;
        const void *payload;
        size_t raw_len, payload_len, flated_len = 0, jpeg_len = 0;
        const char *filter = NULL;
        int ok;

        if (!img->rgb) continue;
        id = pdf_reserve(&ctx->doc);
        if (!id) return 0;
        img->obj_id = id;

        scaled = pdf_downsample_rgb(img->rgb, img->width, img->height, &w, &h,
                                    img->disp_w, img->disp_h);
        rgb = scaled ? scaled : img->rgb;
        raw_len = (size_t)w * (size_t)h * 3u;
        payload = rgb;
        payload_len = raw_len;

        if (raw_len >= 512u) {
            int do_flate = raw_len < 262144u;
            unsigned char *sample_z = NULL;
            size_t sample_z_len = 0, sample_n = raw_len < 131072u ? raw_len : 131072u;
            if (!do_flate &&
                yamd_zlib_compress(rgb, sample_n, PDF_CONTENT_COMPRESS_EFFORT, &sample_z,
                                   &sample_z_len) == 0) {
                /* Lossless only pays off (and looks better than JPEG) when the
                 * picture is flat-color/screenshot-like: sample compresses <60%. */
                if (sample_z_len * 5u < sample_n * 3u) do_flate = 1;
            }
            free(sample_z);
            if (do_flate &&
                yamd_zlib_compress(rgb, raw_len, PDF_CONTENT_COMPRESS_EFFORT, &flated,
                                   &flated_len) == 0 &&
                flated_len < raw_len) {
                payload = flated;
                payload_len = flated_len;
                filter = " /Filter /FlateDecode";
            }
        }

        /* Photos and complex renders compress far smaller as JPEG; flat-color
         * diagrams and screenshots keep lossless Flate when Flate is close. */
        if (w >= 32 && h >= 32 && (size_t)w * (size_t)h <= 67108864u) {
            size_t px, pn = (size_t)w * (size_t)h;
            rgba = (unsigned char *)malloc(pn * 4u);
            if (rgba) {
                for (px = 0; px < pn; px++) {
                    rgba[px * 4u] = rgb[px * 3u];
                    rgba[px * 4u + 1u] = rgb[px * 3u + 1u];
                    rgba[px * 4u + 2u] = rgb[px * 3u + 2u];
                    rgba[px * 4u + 3u] = 255u;
                }
                if (yamd_jpeg_encode(rgba, (uint32_t)w, (uint32_t)h, PDF_IMAGE_JPEG_QUALITY,
                                     &jpeg, &jpeg_len) == 0 &&
                    jpeg_len > 0 && jpeg_len * 4u < payload_len * 3u) {
                    payload = jpeg;
                    payload_len = jpeg_len;
                    filter = " /Filter /DCTDecode";
                }
            }
        }

        snprintf(extra, sizeof extra,
                 " /Type /XObject /Subtype /Image /Width %d /Height %d "
                 "/ColorSpace /DeviceRGB /BitsPerComponent 8%s",
                 w, h, filter ? filter : "");
        ok = pdf_write_stream(&ctx->doc, id, payload, payload_len, extra);
        free(scaled);
        free(flated);
        free(jpeg);
        free(rgba);
        if (!ok) return 0;
    }
    return 1;
}

static int pdf_write_outlines(pdf_ctx *ctx) {
    int i, count = 0, first = 0, last = 0;
    int *ids;
    int *index;
    int res;
    if (!ctx->opt->bookmarks) return 1;
    for (i = 0; i < ctx->heading_count; i++) {
        if (ctx->headings[i].top >= 0.0) count++;
    }
    if (count == 0) return 1;
    ids = (int *)calloc((size_t)count, sizeof *ids);
    index = (int *)calloc((size_t)count, sizeof *index);
    if (!ids || !index) {
        free(ids);
        free(index);
        return 0;
    }
    ctx->outline_root = pdf_reserve(&ctx->doc);
    if (!ctx->outline_root) {
        free(ids);
        free(index);
        return 0;
    }
    for (i = 0; i < count; i++) {
        ids[i] = pdf_reserve(&ctx->doc);
        if (!ids[i]) {
            free(ids);
            free(index);
            return 0;
        }
    }
    res = 0;
    for (i = 0; i < ctx->heading_count; i++) {
        if (ctx->headings[i].top < 0.0) continue;
        if (res < count) index[res++] = i;
    }
    first = ids[0];
    last = ids[count - 1];
    {
        yamd_md_buf b;
        yamd_md_buf_init(&b);
        if (!pdf_printf(&b, "<< /Type /Outlines /First %d 0 R /Last %d 0 R /Count %d >>", first,
                        last, count)) {
            yamd_md_buf_free(&b);
            free(ids);
            free(index);
            return 0;
        }
        if (!pdf_set_buf(&ctx->doc, ctx->outline_root, &b)) {
            free(ids);
            free(index);
            return 0;
        }
    }
    for (i = 0; i < count; i++) {
        const pdf_heading *h = &ctx->headings[index[i]];
        int page = pdf_page_for(ctx, h->top);
        double y = ctx->page_h - pdf_local_top(ctx, page, h->top);
        yamd_md_buf b;
        yamd_md_buf_init(&b);
        if (!pdf_puts(&b, "<< /Title ")) goto fail;
        pdf_text_string(&b, h->text);
        if (!pdf_printf(&b, " /Parent %d 0 R", ctx->outline_root)) goto fail;
        if (i > 0 && !pdf_printf(&b, " /Prev %d 0 R", ids[i - 1])) goto fail;
        if (i + 1 < count && !pdf_printf(&b, " /Next %d 0 R", ids[i + 1])) goto fail;
        if (!pdf_printf(&b, " /Dest [%d 0 R /XYZ %.2f %.2f null] >>",
                        ctx->pages[page].obj_page, ctx->content_left, y))
            goto fail;
        if (!pdf_set_buf(&ctx->doc, ids[i], &b)) goto fail;
        continue;
    fail:
        yamd_md_buf_free(&b);
        free(ids);
        free(index);
        return 0;
    }
    ctx->outline_count = count;
    free(ids);
    free(index);
    return 1;
}

static int pdf_write_document(pdf_ctx *ctx) {
    int i;
    yamd_md_buf b;

    if (!pdf_write_fonts(ctx)) return 0;
    if (!pdf_write_images(ctx)) return 0;
    if (!pdf_write_outlines(ctx)) return 0;

    /* Resources: all fonts and images share one dictionary. */
    yamd_md_buf_init(&b);
    if (!pdf_puts(&b, "<< /ProcSet [/PDF /Text /ImageC] /Font << ")) goto fail;
    for (i = 0; i < ctx->font_count; i++) {
        if (!pdf_printf(&b, "/F%d %d 0 R ", ctx->font_list[i].res_no,
                        ctx->font_list[i].obj_font))
            goto fail;
    }
    if (!pdf_puts(&b, ">> /XObject << ")) goto fail;
    for (i = 0; i < ctx->image_count; i++) {
        if (ctx->image_list[i].rgb && ctx->image_list[i].res_no > 0) {
            if (!pdf_printf(&b, "/Im%d %d 0 R ", ctx->image_list[i].res_no,
                            ctx->image_list[i].obj_id))
                goto fail;
        }
    }
    if (!pdf_puts(&b, ">> >>")) goto fail;
    if (!pdf_set_buf(&ctx->doc, ctx->obj_resources, &b)) goto fail;

    /* Pages tree. */
    yamd_md_buf_init(&b);
    if (!pdf_puts(&b, "<< /Type /Pages /Kids [")) goto fail;
    for (i = 0; i < ctx->page_count; i++) {
        if (!pdf_printf(&b, "%d 0 R ", ctx->pages[i].obj_page)) goto fail;
    }
    if (!pdf_printf(&b, "] /Count %d /MediaBox [0 0 %.2f %.2f] >>", ctx->page_count,
                    ctx->page_w, ctx->page_h))
        goto fail;
    if (!pdf_set_buf(&ctx->doc, ctx->obj_pages, &b)) goto fail;

    /* Page objects and their content streams. Content streams dominate the
     * file and are mostly repetitive operators, so large ones go through
     * zlib/FlateDecode; small streams stay raw (compression would cost more
     * than it saves). */
    for (i = 0; i < ctx->page_count; i++) {
        pdf_page *pg = &ctx->pages[i];
        const void *stream = pg->content.data;
        size_t stream_len = pg->content.len;
        const char *filter = NULL;
        unsigned char *packed = NULL;
        size_t packed_len = 0;
        if (pdf_is_cancelled(ctx)) {
            free(packed);
            if (ctx->err && ctx->err_cap) pdf_error(ctx->err, ctx->err_cap, "cancelled");
            return 0;
        }
        if (stream_len >= PDF_CONTENT_COMPRESS_MIN &&
            yamd_zlib_compress((const unsigned char *)pg->content.data, stream_len,
                               PDF_CONTENT_COMPRESS_EFFORT, &packed, &packed_len) == 0) {
            if (packed_len + 16 < stream_len) {
                stream = packed;
                stream_len = packed_len;
                filter = " /Filter /FlateDecode";
            } else {
                free(packed);
                packed = NULL;
            }
        }
        if (!pdf_write_stream(&ctx->doc, pg->obj_content, stream, stream_len, filter)) {
            free(packed);
            return 0;
        }
        free(packed);
        yamd_md_buf_init(&b);
        if (!pdf_printf(&b,
                        "<< /Type /Page /Parent %d 0 R /MediaBox [0 0 %.2f %.2f] "
                        "/Resources %d 0 R /Contents %d 0 R",
                        ctx->obj_pages, ctx->page_w, ctx->page_h, ctx->obj_resources,
                        pg->obj_content))
            goto fail;
        if (pg->annots.len > 0) {
            if (!pdf_puts(&b, " /Annots [ ")) goto fail;
            if (!pdf_append(&b, pg->annots.data, pg->annots.len)) goto fail;
            if (!pdf_puts(&b, "]")) goto fail;
        }
        if (!pdf_puts(&b, " >>")) goto fail;
        if (!pdf_set_buf(&ctx->doc, pg->obj_page, &b)) goto fail;
    }

    /* Catalog. */
    yamd_md_buf_init(&b);
    if (!pdf_printf(&b, "<< /Type /Catalog /Pages %d 0 R", ctx->obj_pages)) goto fail;
    if (ctx->outline_root > 0 &&
        !pdf_printf(&b, " /Outlines %d 0 R /PageMode /UseOutlines", ctx->outline_root))
        goto fail;
    if (!pdf_puts(&b, " >>")) goto fail;
    if (!pdf_set_buf(&ctx->doc, ctx->obj_catalog, &b)) goto fail;

    /* Info dictionary. */
    yamd_md_buf_init(&b);
    if (!pdf_puts(&b, "<< /Title ")) goto fail;
    pdf_text_string(&b, ctx->opt->title && ctx->opt->title[0] ? ctx->opt->title : "Document");
    if (!pdf_puts(&b, " /Author ")) goto fail;
    pdf_text_string(&b, ctx->opt->author ? ctx->opt->author : "");
    if (!pdf_puts(&b, " /Subject ")) goto fail;
    pdf_text_string(&b, ctx->opt->subject ? ctx->opt->subject : "");
    if (!pdf_puts(&b, " /Keywords ")) goto fail;
    pdf_text_string(&b, ctx->opt->keywords ? ctx->opt->keywords : "");
    if (!pdf_puts(&b, " /Creator (YaMD) /Producer (YaMD) >>")) goto fail;
    if (!pdf_set_buf(&ctx->doc, ctx->obj_info, &b)) goto fail;
    return 1;

fail:
    yamd_md_buf_free(&b);
    return 0;
}

static int pdf_serialize(pdf_doc *doc, unsigned char **out, size_t *out_len) {
    yamd_md_buf b;
    unsigned long *offsets;
    unsigned long xref;
    int i, ok = 1;

    yamd_md_buf_init(&b);
    offsets = (unsigned long *)calloc((size_t)doc->count + 1, sizeof *offsets);
    if (!offsets) {
        yamd_md_buf_free(&b);
        return 0;
    }
    ok = pdf_puts(&b, "%PDF-1.7\n%\xE2\xE3\xCF\xD3\n");
    for (i = 1; i <= doc->count && ok; i++) {
        offsets[i] = (unsigned long)b.len;
        ok = pdf_printf(&b, "%d 0 obj\n", i);
        if (ok && doc->objs[i - 1].len)
            ok = pdf_append(&b, doc->objs[i - 1].data, doc->objs[i - 1].len);
        if (ok) ok = pdf_puts(&b, "\nendobj\n");
    }
    xref = (unsigned long)b.len;
    if (ok) ok = pdf_printf(&b, "xref\n0 %d\n0000000000 65535 f \n", doc->count + 1);
    for (i = 1; i <= doc->count && ok; i++) {
        ok = pdf_printf(&b, "%010lu 00000 n \n", offsets[i]);
    }
    if (ok)
        ok = pdf_printf(&b,
                        "trailer\n<< /Size %d /Root %d 0 R /Info %d 0 R >>\nstartxref\n%lu\n%%%%EOF\n",
                        doc->count + 1, 1, 3, xref);
    free(offsets);
    if (!ok || !b.data) {
        yamd_md_buf_free(&b);
        return 0;
    }
    *out = (unsigned char *)b.data;
    *out_len = b.len;
    return 1;
}

int yamd_export_pdf(const char *markdown, size_t len, const yamd_pdf_options *options,
                    const struct yamd_font_chain *fonts, struct yamd_image_cache *images,
                    int (*cancelled)(void *user), void *cancel_user, unsigned char **out,
                    size_t *out_len, char *err, size_t err_cap) {
    pdf_ctx ctx;
    yamd_pdf_options defaults;
    const yamd_pdf_options *opt = options;
    yamd_md_options mopts;
    yamd_layout_options lo;
    int i;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len) {
        pdf_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!markdown && len) {
        pdf_error(err, err_cap, "invalid markdown");
        return 0;
    }
    if (!opt) {
        yamd_pdf_options_init(&defaults);
        opt = &defaults;
    }
    memset(&ctx, 0, sizeof ctx);
    ctx.glyph_cache = (pdf_glyph_cache *)calloc(PDF_GLYPH_CACHE_SIZE, sizeof(pdf_glyph_cache));
    if (!ctx.glyph_cache) {
        pdf_error(err, err_cap, "out of memory");
        return 0;
    }
    ctx.opt = opt;
    ctx.fonts = fonts;
    ctx.images = images;
    ctx.cancelled = cancelled;
    ctx.cancel_user = cancel_user;
    ctx.err = err;
    ctx.err_cap = err_cap;
    if (!yamd_pdf_paper_size(opt->paper, &ctx.page_w, &ctx.page_h)) {
        pdf_error(err, err_cap, "invalid PDF paper");
        pdf_ctx_free(&ctx);
        return 0;
    }
    if (!yamd_pdf_parse_margins(opt->margins, ctx.margin)) {
        pdf_error(err, err_cap, "invalid PDF margins");
        pdf_ctx_free(&ctx);
        return 0;
    }
    ctx.content_left = ctx.margin[3];
    ctx.content_top = ctx.margin[0];
    ctx.content_w = ctx.page_w - ctx.margin[3] - ctx.margin[1];
    ctx.content_h = ctx.page_h - ctx.margin[0] - ctx.margin[2];
    if (!(ctx.content_w > 10.0) || !(ctx.content_h > 10.0)) {
        pdf_error(err, err_cap, "invalid PDF margins");
        pdf_ctx_free(&ctx);
        return 0;
    }
    ctx.body_size = 11.0;
    if (images && opt->base_dir) yamd_image_cache_set_base_dir(images, opt->base_dir);

    if (pdf_is_cancelled(&ctx)) {
        pdf_error(err, err_cap, "cancelled");
        pdf_ctx_free(&ctx);
        return 0;
    }
    yamd_md_options_typora(&mopts);
    if (opt->strict) {
        size_t skip = yamd_export_skip_front_matter(markdown, len);
        mopts.strict = 1;
        if (skip > 0) {
            markdown += skip;
            len -= skip;
        }
    }
    ctx.md = yamd_md_parse(markdown ? markdown : "", len, &mopts);
    if (!ctx.md) {
        pdf_error(err, err_cap, "cannot parse markdown");
        pdf_ctx_free(&ctx);
        return 0;
    }
    if (yamd_md_ensure_inlines(ctx.md, NULL) != 0) {
        pdf_error(err, err_cap, "cannot parse markdown");
        pdf_ctx_free(&ctx);
        return 0;
    }
    if (!pdf_collect_headings(&ctx, yamd_md_root_const(ctx.md)) ||
        !pdf_collect_links(&ctx, yamd_md_root_const(ctx.md))) {
        pdf_error(err, err_cap, "out of memory");
        pdf_ctx_free(&ctx);
        return 0;
    }
    yamd_theme_init(&ctx.theme, opt->dark ? YAMD_THEME_DARK : YAMD_THEME_LIGHT);
    if (opt->themes_dir && opt->themes_dir[0]) {
        const char *tname = opt->theme_name && opt->theme_name[0] ? opt->theme_name : NULL;
        (void)yamd_theme_load_cascade(&ctx.theme, opt->themes_dir, tname);
    }

    yamd_layout_options_init(&lo);
    lo.width = ctx.content_w;
    lo.font_size = ctx.body_size;
    lo.line_height = 1.5;
    lo.fonts = fonts;
    lo.image_size = images ? yamd_image_cache_size : NULL;
    lo.image_ctx = images;
    lo.image_label_fallback = 1;
    lo.highlight_code = 1;
    /* Formula and diagram blocks are laid out and drawn by the PDF walker
     * (text, fraction rules, diagram boxes, arrows and labels). Tall visual
     * blocks split across pages in pdf_walk rather than being scaled down. */
    lo.math_diagrams = 1;
    ctx.column = yamd_layout_document(ctx.md, &lo);
    if (!ctx.column) {
        pdf_error(err, err_cap, "cannot lay out the document");
        pdf_ctx_free(&ctx);
        return 0;
    }
    if (pdf_is_cancelled(&ctx)) {
        pdf_error(err, err_cap, "cancelled");
        pdf_ctx_free(&ctx);
        return 0;
    }
    /* Remove forced-break HTML marker blocks from the box tree and record their
     * positions before walking so raw HTML sources are not drawn (FR-IO-009). */
    if (!pdf_collect_html_breaks(&ctx)) {
        pdf_error(err, err_cap, "out of memory");
        pdf_ctx_free(&ctx);
        return 0;
    }
    if (!pdf_walk(&ctx, ctx.column, 0.0, 0.0, YAMD_PLACE_BODY, ctx.content_w, 0)) {
        pdf_error(err, err_cap, "out of memory");
        pdf_ctx_free(&ctx);
        return 0;
    }
    if (!pdf_paginate(&ctx)) {
        pdf_error(err, err_cap, "out of memory");
        pdf_ctx_free(&ctx);
        return 0;
    }
    ctx.pages = (pdf_page *)calloc((size_t)ctx.page_count, sizeof *ctx.pages);
    if (!ctx.pages) {
        pdf_error(err, err_cap, "out of memory");
        pdf_ctx_free(&ctx);
        return 0;
    }
    for (i = 0; i < ctx.page_count; i++) {
        yamd_md_buf_init(&ctx.pages[i].content);
        yamd_md_buf_init(&ctx.pages[i].annots);
    }
    ctx.obj_catalog = pdf_reserve(&ctx.doc);
    ctx.obj_pages = pdf_reserve(&ctx.doc);
    ctx.obj_info = pdf_reserve(&ctx.doc);
    ctx.obj_resources = pdf_reserve(&ctx.doc);
    if (!ctx.obj_catalog || !ctx.obj_pages || !ctx.obj_info || !ctx.obj_resources) {
        pdf_error(err, err_cap, "out of memory");
        pdf_ctx_free(&ctx);
        return 0;
    }
    for (i = 0; i < ctx.page_count; i++) {
        ctx.pages[i].obj_page = pdf_reserve(&ctx.doc);
        ctx.pages[i].obj_content = pdf_reserve(&ctx.doc);
        if (!ctx.pages[i].obj_page || !ctx.pages[i].obj_content) {
            pdf_error(err, err_cap, "out of memory");
            pdf_ctx_free(&ctx);
            return 0;
        }
    }
    if (!pdf_emit_items(&ctx) || !pdf_emit_header_footer(&ctx)) {
        pdf_error(err, err_cap, "out of memory");
        pdf_ctx_free(&ctx);
        return 0;
    }
    if (pdf_is_cancelled(&ctx)) {
        pdf_error(err, err_cap, "cancelled");
        pdf_ctx_free(&ctx);
        return 0;
    }
    if (!pdf_write_document(&ctx)) {
        if (!(err && err_cap && err[0])) pdf_error(err, err_cap, "out of memory");
        pdf_ctx_free(&ctx);
        return 0;
    }
    if (!pdf_serialize(&ctx.doc, out, out_len)) {
        pdf_error(err, err_cap, "out of memory");
        pdf_ctx_free(&ctx);
        return 0;
    }
    pdf_ctx_free(&ctx);
    return 1;
}

int yamd_export_pdf_file(const char *markdown, size_t len, const yamd_pdf_options *options,
                         const struct yamd_font_chain *fonts, struct yamd_image_cache *images,
                         const char *path, int (*cancelled)(void *user), void *cancel_user,
                         char *err, size_t err_cap) {
    unsigned char *bytes = NULL;
    size_t blen = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        pdf_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_pdf(markdown, len, options, fonts, images, cancelled, cancel_user, &bytes,
                         &blen, err, err_cap))
        return 0;
    ok = yamd_export_write_file((const char *)bytes, blen, path, cancelled, cancel_user, err,
                                err_cap);
    free(bytes);
    return ok;
}
