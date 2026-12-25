#include "service/export_docx.h"
#include "service/i18n.h"

#include "core/md.h"
#include "core/zip.h"
#include "service/export_util.h"
#include "service/io.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct docx_style {
    int bold;
    int italic;
    int strike;
    int highlight;
    int sub;
    int sup;
    int code;
    int math;
    int link;
} docx_style;

typedef struct docx_link {
    char *url;
    int id;
} docx_link;

typedef struct docx_footnote {
    const yamd_md_node *def;
} docx_footnote;

typedef struct docx_num {
    int ordered;
    int start;
    int ilvl;
} docx_num;

typedef struct docx_img_item {
    char *url;
    char part[64];
    char rid[24];
    char ext[8];
    const char *mime;
    unsigned width;
    unsigned height;
    unsigned char *data;
    size_t size;
} docx_img_item;

typedef struct docx_ctx {
    const yamd_md_node *root;
    const char *base_dir;
    docx_img_item *media;
    int media_count;
    int media_cap;
    int drawing_seq;
    yamd_md_buf body;
    docx_link *links;
    int link_count;
    int link_cap;
    docx_footnote *footnotes;
    int footnote_count;
    int footnote_cap;
    docx_num *nums;
    int num_count;
    int num_cap;
    int quote_depth;
    int list_depth;
} docx_ctx;

static void docx_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static void docx_puts(docx_ctx *ctx, const char *s) {
    (void)yamd_md_buf_puts(&ctx->body, s);
}

static void docx_printf(docx_ctx *ctx, const char *fmt, int value) {
    char buf[128];
    snprintf(buf, sizeof buf, fmt, value);
    docx_puts(ctx, buf);
}

static const yamd_md_node *docx_find_footnote(const yamd_md_node *node, const char *label) {
    const yamd_md_node *child;
    if (!node || !label) return NULL;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_FOOTNOTE_DEF && child->label &&
            strcmp(child->label, label) == 0)
            return child;
        {
            const yamd_md_node *hit = docx_find_footnote(child, label);
            if (hit) return hit;
        }
    }
    return NULL;
}

static int docx_add_footnote(docx_ctx *ctx, const yamd_md_node *def) {
    if (ctx->footnote_count == ctx->footnote_cap) {
        int next = ctx->footnote_cap ? ctx->footnote_cap * 2 : 8;
        docx_footnote *grown =
            (docx_footnote *)realloc(ctx->footnotes, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->footnotes = grown;
        ctx->footnote_cap = next;
    }
    ctx->footnotes[ctx->footnote_count].def = def;
    ctx->footnote_count++;
    return ctx->footnote_count;
}

static int docx_link_id(docx_ctx *ctx, const char *url) {
    int i;
    size_t len;
    for (i = 0; i < ctx->link_count; i++) {
        if (strcmp(ctx->links[i].url, url) == 0) return ctx->links[i].id;
    }
    if (ctx->link_count == ctx->link_cap) {
        int next = ctx->link_cap ? ctx->link_cap * 2 : 8;
        docx_link *grown = (docx_link *)realloc(ctx->links, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->links = grown;
        ctx->link_cap = next;
    }
    if (!ctx->links || ctx->link_count < 0 || ctx->link_count >= ctx->link_cap) return 0;
    len = strlen(url);
    ctx->links[ctx->link_count].url = (char *)malloc(len + 1);
    if (!ctx->links[ctx->link_count].url) return 0;
    memcpy(ctx->links[ctx->link_count].url, url, len + 1);
    ctx->links[ctx->link_count].id = 4 + ctx->link_count;
    ctx->link_count++;
    return ctx->links[ctx->link_count - 1].id;
}

static int docx_num_alloc(docx_ctx *ctx, int ordered, int start, int ilvl) {
    if (ctx->num_count == ctx->num_cap) {
        int next = ctx->num_cap ? ctx->num_cap * 2 : 8;
        docx_num *grown = (docx_num *)realloc(ctx->nums, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->nums = grown;
        ctx->num_cap = next;
    }
    ctx->nums[ctx->num_count].ordered = ordered ? 1 : 0;
    ctx->nums[ctx->num_count].start = start > 0 ? start : 1;
    ctx->nums[ctx->num_count].ilvl = ilvl < 0 ? 0 : ilvl > 8 ? 8 : ilvl;
    ctx->num_count++;
    return ctx->num_count;
}

static void docx_pPr(docx_ctx *ctx, const char *style, const char *jc, int num_id, int ilvl) {
    int q = ctx->quote_depth;
    docx_puts(ctx, "<w:pPr>");
    if (style && style[0]) {
        docx_puts(ctx, "<w:pStyle w:val=\"");
        docx_puts(ctx, style);
        docx_puts(ctx, "\"/>");
    }
    if (q > 0)
        docx_puts(ctx, "<w:pBdr><w:left w:val=\"single\" w:sz=\"18\" w:space=\"8\" "
                       "w:color=\"CCCCCC\"/></w:pBdr>");
    if (num_id > 0) {
        docx_puts(ctx, "<w:numPr><w:ilvl w:val=\"");
        docx_printf(ctx, "%d", ilvl);
        docx_puts(ctx, "\"/><w:numId w:val=\"");
        docx_printf(ctx, "%d", num_id);
        docx_puts(ctx, "\"/></w:numPr>");
    } else if (q > 0 || ctx->list_depth > 0) {
        int left = q * 360 + ctx->list_depth * 720;
        docx_puts(ctx, "<w:ind w:left=\"");
        docx_printf(ctx, "%d", left);
        docx_puts(ctx, "\"/>");
    }
    if (jc && jc[0]) {
        docx_puts(ctx, "<w:jc w:val=\"");
        docx_puts(ctx, jc);
        docx_puts(ctx, "\"/>");
    }
    docx_puts(ctx, "</w:pPr>");
}

static void docx_run(docx_ctx *ctx, const char *text, size_t len, const docx_style *st) {
    int any;
    if (!text || len == 0) return;
    any = st && (st->link || st->bold || st->italic || st->strike || st->highlight ||
                 st->sub || st->sup || st->code || st->math);
    docx_puts(ctx, "<w:r>");
    if (any) {
        docx_puts(ctx, "<w:rPr>");
        if (st->link) docx_puts(ctx, "<w:rStyle w:val=\"Hyperlink\"/>");
        if (st->code)
            docx_puts(ctx, "<w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/>");
        else if (st->math)
            docx_puts(ctx, "<w:rFonts w:ascii=\"Cambria Math\" w:hAnsi=\"Cambria Math\"/>");
        if (st->bold) docx_puts(ctx, "<w:b/>");
        if (st->italic) docx_puts(ctx, "<w:i/>");
        if (st->strike) docx_puts(ctx, "<w:strike/>");
        if (st->highlight) docx_puts(ctx, "<w:highlight w:val=\"yellow\"/>");
        if (st->sub) docx_puts(ctx, "<w:vertAlign w:val=\"subscript\"/>");
        else if (st->sup) docx_puts(ctx, "<w:vertAlign w:val=\"superscript\"/>");
        docx_puts(ctx, "</w:rPr>");
    }
    docx_puts(ctx, "<w:t xml:space=\"preserve\">");
    yamd_export_xml_escape(&ctx->body, text, len, 0);
    docx_puts(ctx, "</w:t></w:r>");
}

static void docx_inline_children(docx_ctx *ctx, const yamd_md_node *node,
                                 const docx_style *st);

static const docx_img_item *docx_embed_image(docx_ctx *ctx, const char *url) {
    yamd_export_image_data im;
    docx_img_item *slot;
    int i;
    if (!ctx || !ctx->base_dir || !url || !url[0]) return NULL;
    for (i = 0; i < ctx->media_count; i++)
        if (strcmp(ctx->media[i].url, url) == 0) return &ctx->media[i];
    if (ctx->media_count >= 512) return NULL;
    if (!yamd_export_load_local_image(ctx->base_dir, url, &im)) return NULL;
    if (ctx->media_count == ctx->media_cap) {
        int next = ctx->media_cap ? ctx->media_cap * 2 : 16;
        docx_img_item *grown =
            (docx_img_item *)realloc(ctx->media, (size_t)next * sizeof *grown);
        if (!grown) {
            yamd_export_image_data_free(&im);
            return NULL;
        }
        ctx->media = grown;
        ctx->media_cap = next;
    }
    if (!ctx->media || ctx->media_count < 0 || ctx->media_count >= ctx->media_cap) {
        yamd_export_image_data_free(&im);
        return NULL;
    }
    slot = &ctx->media[ctx->media_count];
    memset(slot, 0, sizeof *slot);
    slot->url = (char *)malloc(strlen(url) + 1);
    if (!slot->url) {
        yamd_export_image_data_free(&im);
        return NULL;
    }
    memcpy(slot->url, url, strlen(url) + 1);
    slot->data = im.data;
    slot->size = im.size;
    slot->mime = im.mime;
    slot->width = im.width ? im.width : 320;
    slot->height = im.height ? im.height : 240;
    memcpy(slot->ext, im.ext, sizeof slot->ext);
    snprintf(slot->part, sizeof slot->part, "media/image%d.%s", ctx->media_count + 1, im.ext);
    snprintf(slot->rid, sizeof slot->rid, "rIdImg%d", ctx->media_count + 1);
    ctx->media_count++;
    im.data = NULL;
    yamd_export_image_data_free(&im);
    return slot;
}

static void docx_drawing(docx_ctx *ctx, const docx_img_item *it, const yamd_md_buf *alt) {
    unsigned long cx = (unsigned long)it->width * 9525ul;
    unsigned long cy = (unsigned long)it->height * 9525ul;
    char ex_s[32], ey_s[32];
    if (cx > 5486400ul) {
        cy = (unsigned long)((unsigned long long)cy * 5486400ull / cx);
        cx = 5486400ul;
    }
    if (cy > 7315200ul) {
        cx = (unsigned long)((unsigned long long)cx * 7315200ull / cy);
        cy = 7315200ul;
    }
    if (cx == 0) cx = 1;
    if (cy == 0) cy = 1;
    snprintf(ex_s, sizeof ex_s, "%lu", cx);
    snprintf(ey_s, sizeof ey_s, "%lu", cy);
    ctx->drawing_seq++;
    docx_puts(ctx, "<w:r><w:drawing>"
                   "<wp:inline xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/"
                   "wordprocessingDrawing\" distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\">"
                   "<wp:extent cx=\"");
    docx_puts(ctx, ex_s);
    docx_puts(ctx, "\" cy=\"");
    docx_puts(ctx, ey_s);
    docx_puts(ctx, "\"/><wp:docPr id=\"");
    docx_printf(ctx, "%d", ctx->drawing_seq);
    docx_puts(ctx, "\" name=\"Picture ");
    docx_printf(ctx, "%d", ctx->drawing_seq);
    docx_puts(ctx, "\" descr=\"");
    yamd_export_xml_escape(&ctx->body, alt && alt->data ? alt->data : "",
                           alt ? alt->len : 0, 1);
    docx_puts(ctx, "\"/><a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/"
                   "main\"><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/"
                   "2006/picture\"><pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/"
                   "drawingml/2006/picture\"><pic:nvPicPr><pic:cNvPr id=\"");
    docx_printf(ctx, "%d", ctx->drawing_seq);
    docx_puts(ctx, "\" name=\"Picture ");
    docx_printf(ctx, "%d", ctx->drawing_seq);
    docx_puts(ctx, "\"/></pic:nvPicPr><pic:blipFill><a:blip r:embed=\"");
    docx_puts(ctx, it->rid);
    docx_puts(ctx, "\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/"
                   "relationships\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
                   "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"");
    docx_puts(ctx, ex_s);
    docx_puts(ctx, "\" cy=\"");
    docx_puts(ctx, ey_s);
    docx_puts(ctx, "\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr>"
                   "</pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>");
}

static void docx_image(docx_ctx *ctx, const yamd_md_node *child, const docx_style *st) {
    const char *url = child->url ? child->url : "";
    yamd_md_buf alt;
    yamd_md_buf_init(&alt);
    yamd_export_plain_text(child, &alt);
    if (url[0] && yamd_export_url_safe(url)) {
        const docx_img_item *embedded = docx_embed_image(ctx, url);
        if (embedded) {
            docx_drawing(ctx, embedded, &alt);
            yamd_md_buf_free(&alt);
            return;
        }
        docx_puts(ctx, "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r>"
                       "<w:instrText xml:space=\"preserve\"> INCLUDEPICTURE \"");
        yamd_export_xml_escape(&ctx->body, url, strlen(url), 1);
        docx_puts(ctx, "\" \\d </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/>"
                       "</w:r>");
        docx_run(ctx, alt.data ? alt.data : "", alt.len, st);
        docx_puts(ctx, "<w:r><w:fldChar w:fldCharType=\"end\"/></w:r>");
    } else {
        yamd_md_buf label;
        yamd_md_buf_init(&label);
        (void)yamd_md_buf_puts(&label, "[Image");
        if (alt.len) {
            (void)yamd_md_buf_puts(&label, ": ");
            (void)yamd_md_buf_append(&label, alt.data ? alt.data : "", alt.len);
        }
        (void)yamd_md_buf_puts(&label, "]");
        docx_run(ctx, label.data ? label.data : "", label.len, st);
        yamd_md_buf_free(&label);
    }
    yamd_md_buf_free(&alt);
}

static void docx_inline_child(docx_ctx *ctx, const yamd_md_node *child, const docx_style *st) {
    const char *lit = child->literal ? child->literal : "";
    size_t lit_len = child->literal ? child->literal_len : 0;
    docx_style inner = *st;
    switch (child->type) {
    case YAMD_MD_TEXT:
        docx_run(ctx, lit, lit_len, st);
        break;
    case YAMD_MD_SOFTBREAK:
        docx_run(ctx, " ", 1, st);
        break;
    case YAMD_MD_LINEBREAK:
        docx_puts(ctx, "<w:r><w:br/></w:r>");
        break;
    case YAMD_MD_CODE:
        inner.code = 1;
        docx_run(ctx, lit, lit_len, &inner);
        break;
    case YAMD_MD_HTML_INLINE:
        docx_run(ctx, lit, lit_len, st);
        break;
    case YAMD_MD_MATH_INLINE:
        inner.math = 1;
        docx_run(ctx, lit, lit_len, &inner);
        break;
    case YAMD_MD_EMPH:
        inner.italic = 1;
        docx_inline_children(ctx, child, &inner);
        break;
    case YAMD_MD_STRONG:
        inner.bold = 1;
        docx_inline_children(ctx, child, &inner);
        break;
    case YAMD_MD_DEL:
        inner.strike = 1;
        docx_inline_children(ctx, child, &inner);
        break;
    case YAMD_MD_HIGHLIGHT:
        inner.highlight = 1;
        docx_inline_children(ctx, child, &inner);
        break;
    case YAMD_MD_SUB:
        inner.sub = 1;
        inner.sup = 0;
        docx_run(ctx, lit, lit_len, &inner);
        break;
    case YAMD_MD_SUP:
        inner.sup = 1;
        inner.sub = 0;
        docx_run(ctx, lit, lit_len, &inner);
        break;
    case YAMD_MD_FOOTNOTE_REF: {
        const char *label = child->label ? child->label : "";
        const yamd_md_node *def = docx_find_footnote(ctx->root, label);
        if (def) {
            int id = docx_add_footnote(ctx, def);
            if (id > 0) {
                docx_puts(ctx, "<w:r><w:rPr><w:rStyle w:val=\"FootnoteReference\"/>"
                               "<w:vertAlign w:val=\"superscript\"/></w:rPr>"
                               "<w:footnoteReference w:id=\"");
                docx_printf(ctx, "%d", id);
                docx_puts(ctx, "\"/></w:r>");
            }
        } else {
            yamd_md_buf miss;
            yamd_md_buf_init(&miss);
            (void)yamd_md_buf_puts(&miss, "[^");
            (void)yamd_md_buf_append(&miss, label, strlen(label));
            (void)yamd_md_buf_puts(&miss, "]");
            docx_run(ctx, miss.data ? miss.data : "", miss.len, st);
            yamd_md_buf_free(&miss);
        }
        break;
    }
    case YAMD_MD_LINK: {
        const char *url = child->url ? child->url : "";
        if (url[0] && yamd_export_url_safe(url)) {
            int id = docx_link_id(ctx, url);
            if (id > 0) {
                docx_puts(ctx, "<w:hyperlink r:id=\"rId");
                docx_printf(ctx, "%d", id);
                docx_puts(ctx, "\">");
                inner.link = 1;
                docx_inline_children(ctx, child, &inner);
                docx_puts(ctx, "</w:hyperlink>");
                break;
            }
        }
        docx_inline_children(ctx, child, st);
        break;
    }
    case YAMD_MD_IMAGE:
        docx_image(ctx, child, st);
        break;
    default:
        docx_inline_children(ctx, child, st);
        break;
    }
}

static void docx_inline_children(docx_ctx *ctx, const yamd_md_node *node,
                                 const docx_style *st) {
    const yamd_md_node *child;
    if (!node) return;
    for (child = node->first_child; child; child = child->next)
        docx_inline_child(ctx, child, st);
}

static void docx_inlines(docx_ctx *ctx, const yamd_md_node *node) {
    docx_style st;
    memset(&st, 0, sizeof st);
    docx_inline_children(ctx, node, &st);
}

static void docx_block(docx_ctx *ctx, const yamd_md_node *node);
static void docx_blocks(docx_ctx *ctx, const yamd_md_node *node);

static void docx_blocks(docx_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    for (child = node ? node->first_child : NULL; child; child = child->next)
        docx_block(ctx, child);
}

static void docx_heading(docx_ctx *ctx, const yamd_md_node *node) {
    char style[16];
    int level = node->level < 1 ? 1 : node->level > 6 ? 6 : node->level;
    snprintf(style, sizeof style, "Heading%d", level);
    docx_puts(ctx, "<w:p>");
    docx_pPr(ctx, style, NULL, 0, 0);
    docx_inlines(ctx, node);
    docx_puts(ctx, "</w:p>");
}

static void docx_code_lines(docx_ctx *ctx, const char *s, size_t len) {
    size_t pos = 0;
    int emitted = 0;
    if (!s) s = "";
    while (pos < len) {
        size_t end = pos;
        size_t line_len;
        while (end < len && s[end] != '\n') end++;
        line_len = end - pos;
        if (line_len > 0 && s[pos + line_len - 1] == '\r') line_len--;
        docx_puts(ctx, "<w:p>");
        docx_pPr(ctx, "Code", NULL, 0, 0);
        {
            docx_style st;
            memset(&st, 0, sizeof st);
            st.code = 1;
            if (line_len > 0) docx_run(ctx, s + pos, line_len, &st);
        }
        docx_puts(ctx, "</w:p>");
        emitted = 1;
        pos = end < len ? end + 1 : len;
    }
    if (!emitted) {
        docx_puts(ctx, "<w:p>");
        docx_pPr(ctx, "Code", NULL, 0, 0);
        docx_puts(ctx, "</w:p>");
    }
}

static void docx_math_block(docx_ctx *ctx, const yamd_md_node *node) {
    const char *s = node->literal ? node->literal : "";
    size_t len = node->literal ? node->literal_len : 0;
    docx_style st;
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) len--;
    memset(&st, 0, sizeof st);
    st.math = 1;
    docx_puts(ctx, "<w:p>");
    docx_pPr(ctx, "Normal", "center", 0, 0);
    docx_run(ctx, s, len, &st);
    docx_puts(ctx, "</w:p>");
}

static void docx_toc(docx_ctx *ctx) {
    docx_puts(ctx, "<w:p><w:r><w:fldChar w:fldCharType=\"begin\" w:dirty=\"true\"/></w:r>"
                   "<w:r><w:instrText xml:space=\"preserve\"> TOC \\o \"1-3\" \\h \\z \\u "
                   "</w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r>"
                   "<w:r><w:t xml:space=\"preserve\">Table of Contents</w:t></w:r>"
                   "<w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:p>");
}

static void docx_rule(docx_ctx *ctx) {
    docx_puts(ctx, "<w:p><w:pPr><w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" "
                   "w:space=\"1\" w:color=\"auto\"/></w:pBdr></w:pPr></w:p>");
}

static void docx_list(docx_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *item;
    int depth = ctx->list_depth;
    int ilvl = depth > 8 ? 8 : depth;
    int num_id = docx_num_alloc(ctx, node->ordered, node->list_start, ilvl);
    if (num_id <= 0) return;
    ctx->list_depth = depth + 1;
    for (item = node->first_child; item; item = item->next) {
        const yamd_md_node *sub;
        int numbered = 0, first_para = 1;
        docx_style marker_style;
        if (item->type != YAMD_MD_ITEM) continue;
        memset(&marker_style, 0, sizeof marker_style);
        for (sub = item->first_child; sub; sub = sub->next) {
            if (sub->type == YAMD_MD_PARAGRAPH) {
                docx_puts(ctx, "<w:p>");
                if (!numbered) {
                    docx_pPr(ctx, "ListParagraph", NULL, num_id, ilvl);
                    numbered = 1;
                } else {
                    docx_pPr(ctx, "ListParagraph", NULL, 0, 0);
                }
                if (item->task && first_para) {
                    const char *mk = item->task == 2 ? "[x] " : "[ ] ";
                    docx_run(ctx, mk, strlen(mk), &marker_style);
                }
                first_para = 0;
                docx_inlines(ctx, sub);
                docx_puts(ctx, "</w:p>");
            } else if (sub->type == YAMD_MD_LIST) {
                docx_list(ctx, sub);
            } else {
                docx_block(ctx, sub);
            }
        }
        if (!numbered) {
            docx_puts(ctx, "<w:p>");
            docx_pPr(ctx, "ListParagraph", NULL, num_id, ilvl);
            if (item->task) {
                const char *mk = item->task == 2 ? "[x] " : "[ ] ";
                docx_run(ctx, mk, strlen(mk), &marker_style);
            }
            docx_puts(ctx, "</w:p>");
        }
    }
    ctx->list_depth = depth;
}

static void docx_table(docx_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *row, *cell, *first_row = node->first_child;
    int cols = node->columns;
    int i, width;
    if (cols <= 0 && first_row) {
        for (cell = first_row->first_child; cell; cell = cell->next) cols++;
    }
    if (cols <= 0) cols = 1;
    if (cols > 32) cols = 32;
    width = 9000 / cols;
    docx_puts(ctx, "<w:tbl><w:tblPr><w:tblStyle w:val=\"TableGrid\"/>"
                   "<w:tblW w:w=\"0\" w:type=\"auto\"/></w:tblPr><w:tblGrid>");
    for (i = 0; i < cols; i++) {
        docx_puts(ctx, "<w:gridCol w:w=\"");
        docx_printf(ctx, "%d", width);
        docx_puts(ctx, "\"/>");
    }
    docx_puts(ctx, "</w:tblGrid>");
    for (row = node->first_child; row; row = row->next) {
        if (row->type != YAMD_MD_TABLE_ROW) continue;
        docx_puts(ctx, "<w:tr>");
        if (row->header) docx_puts(ctx, "<w:trPr><w:tblHeader/></w:trPr>");
        for (cell = row->first_child; cell; cell = cell->next) {
            const char *jc = cell->align == 2 ? "center" : cell->align == 3 ? "right" : "left";
            docx_style st;
            memset(&st, 0, sizeof st);
            st.bold = row->header ? 1 : 0;
            docx_puts(ctx, "<w:tc><w:tcPr><w:tcW w:w=\"");
            docx_printf(ctx, "%d", width);
            docx_puts(ctx, "\" w:type=\"dxa\"/></w:tcPr><w:p>");
            docx_pPr(ctx, "TableText", jc, 0, 0);
            docx_inline_children(ctx, cell, &st);
            docx_puts(ctx, "</w:p></w:tc>");
        }
        docx_puts(ctx, "</w:tr>");
    }
    docx_puts(ctx, "</w:tbl>");
}

static void docx_block(docx_ctx *ctx, const yamd_md_node *node) {
    switch (node->type) {
    case YAMD_MD_PARAGRAPH:
        docx_puts(ctx, "<w:p>");
        docx_pPr(ctx, ctx->quote_depth > 0 ? "Quote" : "Normal", NULL, 0, 0);
        docx_inlines(ctx, node);
        docx_puts(ctx, "</w:p>");
        break;
    case YAMD_MD_HEADING:
        docx_heading(ctx, node);
        break;
    case YAMD_MD_THEMATIC_BREAK:
        docx_rule(ctx);
        break;
    case YAMD_MD_CODE_BLOCK:
        docx_code_lines(ctx, node->literal ? node->literal : "",
                        node->literal ? node->literal_len : 0);
        break;
    case YAMD_MD_HTML_BLOCK:
        docx_code_lines(ctx, node->literal ? node->literal : "",
                        node->literal ? node->literal_len : 0);
        break;
    case YAMD_MD_FRONT_MATTER:
    case YAMD_MD_FOOTNOTE_DEF:
        break;
    case YAMD_MD_TOC:
        docx_toc(ctx);
        break;
    case YAMD_MD_MATH_BLOCK:
        docx_math_block(ctx, node);
        break;
    case YAMD_MD_DIAGRAM_BLOCK:
        docx_code_lines(ctx, node->literal ? node->literal : "",
                        node->literal ? node->literal_len : 0);
        break;
    case YAMD_MD_TABLE:
        docx_table(ctx, node);
        break;
    case YAMD_MD_BLOCK_QUOTE: {
        docx_style st;
        memset(&st, 0, sizeof st);
        st.bold = 1;
        ctx->quote_depth++;
        if (node->admonition) {
            static const char *const k_titles[] = { "Note", "Tip", "Important", "Warning",
                                                    "Caution" };
            int kind = node->admonition >= 1 && node->admonition <= 5 ? node->admonition : 1;
            char title[32];
            size_t tlen;
            snprintf(title, sizeof title, "%s:", k_titles[kind - 1]);
            tlen = strlen(title);
            docx_puts(ctx, "<w:p>");
            docx_pPr(ctx, "Quote", NULL, 0, 0);
            docx_run(ctx, title, tlen, &st);
            docx_puts(ctx, "</w:p>");
        }
        docx_blocks(ctx, node);
        ctx->quote_depth--;
        break;
    }
    case YAMD_MD_LIST:
        docx_list(ctx, node);
        break;
    case YAMD_MD_ITEM:
        docx_blocks(ctx, node);
        break;
    default:
        break;
    }
}

static void docx_document_xml(docx_ctx *ctx, yamd_md_buf *out) {
    yamd_md_buf_init(out);
    (void)yamd_md_buf_puts(out,
                           "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                           "<w:document xmlns:w=\"http://schemas.openxmlformats.org/"
                           "wordprocessingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats."
                           "org/officeDocument/2006/relationships\" xmlns:m=\"http://schemas."
                           "openxmlformats.org/officeDocument/2006/math\">\n<w:body>\n");
    if (ctx->body.data && ctx->body.len)
        (void)yamd_md_buf_append(out, ctx->body.data, ctx->body.len);
    (void)yamd_md_buf_puts(out,
                           "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/>"
                           "<w:pgMar w:top=\"1440\" w:right=\"1440\" w:bottom=\"1440\" "
                           "w:left=\"1440\" w:header=\"720\" w:footer=\"720\" w:gutter=\"0\"/>"
                           "</w:sectPr>\n</w:body>\n</w:document>\n");
}

static void docx_footnotes_xml(docx_ctx *ctx, yamd_md_buf *out) {
    yamd_md_buf saved = ctx->body;
    int i;
    yamd_md_buf_init(&ctx->body);
    docx_puts(ctx,
              "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
              "<w:footnotes xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/"
              "main\">\n"
              "<w:footnote w:type=\"separator\" w:id=\"-1\"><w:p><w:r><w:separator/></w:r>"
              "</w:p></w:footnote>\n"
              "<w:footnote w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:r>"
              "<w:continuationSeparator/></w:r></w:p></w:footnote>\n");
    for (i = 0; i < ctx->footnote_count; i++) {
        const yamd_md_node *def = ctx->footnotes[i].def;
        docx_puts(ctx, "<w:footnote w:id=\"");
        docx_printf(ctx, "%d", i + 1);
        docx_puts(ctx, "\"><w:p>");
        docx_pPr(ctx, "FootnoteText", NULL, 0, 0);
        docx_puts(ctx, "<w:r><w:rPr><w:rStyle w:val=\"FootnoteReference\"/>"
                       "<w:vertAlign w:val=\"superscript\"/></w:rPr><w:footnoteRef/></w:r>");
        docx_run(ctx, " ", 1, NULL);
        docx_inlines(ctx, def);
        docx_puts(ctx, "</w:p></w:footnote>\n");
    }
    docx_puts(ctx, "</w:footnotes>\n");
    *out = ctx->body;
    ctx->body = saved;
}

static void docx_numbering_xml(docx_ctx *ctx, yamd_md_buf *out) {
    int abs_id, lvl, i;
    yamd_md_buf_init(out);
    (void)yamd_md_buf_puts(out,
                           "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                           "<w:numbering xmlns:w=\"http://schemas.openxmlformats.org/"
                           "wordprocessingml/2006/main\">\n");
    for (abs_id = 0; abs_id < 2; abs_id++) {
        char buf[128];
        snprintf(buf, sizeof buf, "<w:abstractNum w:abstractNumId=\"%d\">"
                                  "<w:multiLevelType w:val=\"hybridMultilevel\"/>\n", abs_id);
        (void)yamd_md_buf_puts(out, buf);
        for (lvl = 0; lvl < 9; lvl++) {
            snprintf(buf, sizeof buf, "<w:lvl w:ilvl=\"%d\"><w:start w:val=\"1\"/>", lvl);
            (void)yamd_md_buf_puts(out, buf);
            if (abs_id == 0) {
                (void)yamd_md_buf_puts(out, "<w:numFmt w:val=\"bullet\"/>"
                                            "<w:lvlText w:val=\"\xe2\x80\xa2\"/>");
            } else {
                snprintf(buf, sizeof buf, "<w:numFmt w:val=\"decimal\"/>"
                                          "<w:lvlText w:val=\"%%%d.\"/>", lvl + 1);
                (void)yamd_md_buf_puts(out, buf);
            }
            snprintf(buf, sizeof buf, "<w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"%d\" "
                                      "w:hanging=\"360\"/></w:pPr></w:lvl>\n",
                     (lvl + 1) * 720);
            (void)yamd_md_buf_puts(out, buf);
        }
        (void)yamd_md_buf_puts(out, "</w:abstractNum>\n");
    }
    for (i = 0; i < ctx->num_count; i++) {
        char buf[160];
        const docx_num *n = &ctx->nums[i];
        snprintf(buf, sizeof buf, "<w:num w:numId=\"%d\"><w:abstractNumId w:val=\"%d\"/>",
                 i + 1, n->ordered ? 1 : 0);
        (void)yamd_md_buf_puts(out, buf);
        if (n->ordered && n->start != 1) {
            snprintf(buf, sizeof buf, "<w:lvlOverride w:ilvl=\"%d\"><w:startOverride "
                                      "w:val=\"%d\"/></w:lvlOverride>",
                     n->ilvl, n->start);
            (void)yamd_md_buf_puts(out, buf);
        }
        (void)yamd_md_buf_puts(out, "</w:num>\n");
    }
    (void)yamd_md_buf_puts(out, "</w:numbering>\n");
}

static void docx_document_rels_xml(docx_ctx *ctx, yamd_md_buf *out) {
    int i;
    yamd_md_buf_init(out);
    (void)yamd_md_buf_puts(
        out,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/"
        "relationships/styles\" Target=\"styles.xml\"/>\n"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/"
        "relationships/numbering\" Target=\"numbering.xml\"/>\n"
        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/"
        "relationships/footnotes\" Target=\"footnotes.xml\"/>\n");
    for (i = 0; i < ctx->link_count; i++) {
        char head[160];
        snprintf(head, sizeof head,
                 "<Relationship Id=\"rId%d\" Type=\"http://schemas.openxmlformats.org/"
                 "officeDocument/2006/relationships/hyperlink\" Target=\"",
                 ctx->links[i].id);
        (void)yamd_md_buf_puts(out, head);
        yamd_export_xml_escape(out, ctx->links[i].url, strlen(ctx->links[i].url), 1);
        (void)yamd_md_buf_puts(out, "\" TargetMode=\"External\"/>\n");
    }
    for (i = 0; i < ctx->media_count; i++) {
        char head[256];
        snprintf(head, sizeof head,
                 "<Relationship Id=\"%s\" Type=\"http://schemas.openxmlformats.org/"
                 "officeDocument/2006/relationships/image\" Target=\"%s\"/>\n",
                 ctx->media[i].rid, ctx->media[i].part);
        (void)yamd_md_buf_puts(out, head);
    }
    (void)yamd_md_buf_puts(out, "</Relationships>\n");
}

static const char k_docx_content_types[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package."
    "relationships+xml\"/>\n"
    "<Default Extension=\"xml\" ContentType=\"application/xml\"/>\n"
    "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-"
    "officedocument.wordprocessingml.document.main+xml\"/>\n"
    "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-"
    "officedocument.wordprocessingml.styles+xml\"/>\n"
    "<Override PartName=\"/word/numbering.xml\" ContentType=\"application/vnd.openxmlformats-"
    "officedocument.wordprocessingml.numbering+xml\"/>\n"
    "<Override PartName=\"/word/footnotes.xml\" ContentType=\"application/vnd.openxmlformats-"
    "officedocument.wordprocessingml.footnotes+xml\"/>\n"
    "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-"
    "package.core-properties+xml\"/>\n"
    "<Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-"
    "officedocument.extended-properties+xml\"/>\n"
    "</Types>\n";

static const char k_docx_package_rels[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
    "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/"
    "relationships/officeDocument\" Target=\"word/document.xml\"/>\n"
    "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/"
    "relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>\n"
    "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/"
    "relationships/extended-properties\" Target=\"docProps/app.xml\"/>\n"
    "</Relationships>\n";

static const char k_docx_core[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/"
    "core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
    "xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:dcmitype=\"http://purl.org/dc/dcmitype/\" "
    "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">\n"
    "<dc:title>Document</dc:title><dc:creator>YaMD</dc:creator>"
    "<cp:lastModifiedBy>YaMD</cp:lastModifiedBy>\n"
    "</cp:coreProperties>\n";

static const char k_docx_app[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/"
    "extended-properties\" xmlns:vt=\"http://schemas.openxmlformats.org/officeDocument/2006/"
    "docPropsVTypes\">\n"
    "<Application>YaMD</Application>\n"
    "</Properties>\n";

static const char k_docx_styles[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">\n"
    "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Calibri\" "
    "w:hAnsi=\"Calibri\"/><w:sz w:val=\"22\"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr>"
    "<w:spacing w:after=\"120\" w:line=\"276\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault>"
    "</w:docDefaults>\n"
    "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\">"
    "<w:name w:val=\"Normal\"/></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading1\"><w:name w:val=\"heading 1\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:pPr><w:keepNext/>"
    "<w:outlineLvl w:val=\"0\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"36\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading2\"><w:name w:val=\"heading 2\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:pPr><w:keepNext/>"
    "<w:outlineLvl w:val=\"1\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"32\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading3\"><w:name w:val=\"heading 3\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:pPr><w:keepNext/>"
    "<w:outlineLvl w:val=\"2\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"28\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading4\"><w:name w:val=\"heading 4\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:pPr><w:keepNext/>"
    "<w:outlineLvl w:val=\"3\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"26\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading5\"><w:name w:val=\"heading 5\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:pPr><w:keepNext/>"
    "<w:outlineLvl w:val=\"4\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"24\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading6\"><w:name w:val=\"heading 6\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:pPr><w:keepNext/>"
    "<w:outlineLvl w:val=\"5\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"22\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"Code\"><w:name w:val=\"Code\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:pPr><w:shd w:val=\"clear\" w:color=\"auto\" "
    "w:fill=\"F5F5F5\"/></w:pPr><w:rPr><w:rFonts w:ascii=\"Courier New\" "
    "w:hAnsi=\"Courier New\"/><w:sz w:val=\"20\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"Quote\"><w:name w:val=\"Quote\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:rPr><w:i/></w:rPr></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"ListParagraph\"><w:name w:val=\"List Paragraph\"/>"
    "<w:basedOn w:val=\"Normal\"/></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"TableText\"><w:name w:val=\"Table Text\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"0\"/></w:pPr></w:style>\n"
    "<w:style w:type=\"paragraph\" w:styleId=\"FootnoteText\"><w:name w:val=\"footnote text\"/>"
    "<w:basedOn w:val=\"Normal\"/><w:rPr><w:sz w:val=\"20\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"character\" w:styleId=\"CodeChar\"><w:name w:val=\"Code Char\"/>"
    "<w:rPr><w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"character\" w:styleId=\"Hyperlink\"><w:name w:val=\"Hyperlink\"/>"
    "<w:rPr><w:color w:val=\"0563C1\"/><w:u w:val=\"single\"/></w:rPr></w:style>\n"
    "<w:style w:type=\"character\" w:styleId=\"FootnoteReference\">"
    "<w:name w:val=\"footnote reference\"/><w:rPr><w:vertAlign w:val=\"superscript\"/>"
    "</w:rPr></w:style>\n"
    "<w:style w:type=\"table\" w:styleId=\"TableGrid\"><w:name w:val=\"Table Grid\"/>"
    "<w:tblPr><w:tblBorders><w:top w:val=\"single\" w:sz=\"4\" w:space=\"0\" "
    "w:color=\"auto\"/><w:left w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
    "<w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
    "<w:right w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
    "<w:insideH w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
    "<w:insideV w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
    "</w:tblBorders><w:tblCellMar><w:left w:w=\"108\" w:type=\"dxa\"/>"
    "<w:right w:w=\"108\" w:type=\"dxa\"/></w:tblCellMar></w:tblPr></w:style>\n"
    "</w:styles>\n";

static int docx_add(yamd_zip *zip, const char *name, const void *data, size_t len) {
    return yamd_zip_add(zip, name, data, len);
}

static int docx_export_internal(const char *markdown, size_t len, int strict,
                                const char *base_dir, unsigned char **out,
                                size_t *out_len, char *err, size_t err_cap) {
    yamd_md_options mopts;
    yamd_md_document *doc = NULL;
    docx_ctx ctx;
    yamd_md_buf document, footnotes, numbering, rels, content_types;
    yamd_zip *zip = NULL;
    int ok = 0, mi;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len) {
        docx_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!markdown && len) {
        docx_error(err, err_cap, "invalid markdown");
        return 0;
    }
    yamd_md_options_typora(&mopts);
    if (strict) {
        size_t skip = yamd_export_skip_front_matter(markdown, len);
        mopts.strict = 1;
        if (skip > 0) {
            markdown += skip;
            len -= skip;
        }
    }
    doc = yamd_md_parse(markdown ? markdown : "", len, &mopts);
    if (!doc) {
        docx_error(err, err_cap, "cannot parse markdown");
        return 0;
    }
    yamd_md_settle(doc);
    memset(&ctx, 0, sizeof ctx);
    ctx.base_dir = base_dir;
    ctx.root = yamd_md_root_const(doc);
    yamd_md_buf_init(&ctx.body);
    yamd_md_buf_init(&content_types);
    if (ctx.root) docx_blocks(&ctx, ctx.root);

    docx_document_xml(&ctx, &document);
    docx_footnotes_xml(&ctx, &footnotes);
    docx_numbering_xml(&ctx, &numbering);
    docx_document_rels_xml(&ctx, &rels);

    {
        const char *ovr = strstr(k_docx_content_types, "<Override");
        int m;
        if (!ovr) ovr = k_docx_content_types + strlen(k_docx_content_types);
        (void)yamd_md_buf_append(&content_types, k_docx_content_types,
                                 (size_t)(ovr - k_docx_content_types));
        for (m = 0; m < ctx.media_count; m++) {
            int dup = 0, j;
            for (j = 0; j < m; j++)
                if (strcmp(ctx.media[j].ext, ctx.media[m].ext) == 0) dup = 1;
            if (dup) continue;
            (void)yamd_md_buf_puts(&content_types, "<Default Extension=\"");
            (void)yamd_md_buf_puts(&content_types, ctx.media[m].ext);
            (void)yamd_md_buf_puts(&content_types, "\" ContentType=\"");
            (void)yamd_md_buf_puts(&content_types, ctx.media[m].mime);
            (void)yamd_md_buf_puts(&content_types, "\"/>\n");
        }
        (void)yamd_md_buf_puts(&content_types, ovr);
    }

    zip = yamd_zip_create();
    if (!zip) {
        docx_error(err, err_cap, "out of memory");
        goto cleanup;
    }
    ok = docx_add(zip, "[Content_Types].xml", content_types.data ? content_types.data : "",
                  content_types.len) &&
         docx_add(zip, "_rels/.rels", k_docx_package_rels, sizeof k_docx_package_rels - 1) &&
         docx_add(zip, "word/document.xml", document.data ? document.data : "", document.len) &&
         docx_add(zip, "word/styles.xml", k_docx_styles, sizeof k_docx_styles - 1) &&
         docx_add(zip, "word/numbering.xml", numbering.data ? numbering.data : "",
                  numbering.len) &&
         docx_add(zip, "word/footnotes.xml", footnotes.data ? footnotes.data : "",
                  footnotes.len) &&
         docx_add(zip, "word/_rels/document.xml.rels", rels.data ? rels.data : "", rels.len) &&
         docx_add(zip, "docProps/core.xml", k_docx_core, sizeof k_docx_core - 1) &&
         docx_add(zip, "docProps/app.xml", k_docx_app, sizeof k_docx_app - 1);
    for (mi = 0; ok && mi < ctx.media_count; mi++) {
        char zname[96];
        snprintf(zname, sizeof zname, "word/%s", ctx.media[mi].part);
        ok = docx_add(zip, zname, ctx.media[mi].data, ctx.media[mi].size);
    }
    if (ok) ok = yamd_zip_finish(zip, out, out_len);
    if (!ok) {
        docx_error(err, err_cap, "cannot create package");
        if (out) *out = NULL;
        if (out_len) *out_len = 0;
    }

cleanup:
    yamd_zip_free(zip);
    for (mi = 0; mi < ctx.media_count; mi++) {
        free(ctx.media[mi].url);
        free(ctx.media[mi].data);
    }
    free(ctx.media);
    yamd_md_buf_free(&content_types);
    yamd_md_buf_free(&rels);
    yamd_md_buf_free(&numbering);
    yamd_md_buf_free(&footnotes);
    yamd_md_buf_free(&document);
    yamd_md_buf_free(&ctx.body);
    {
        int i;
        for (i = 0; i < ctx.link_count; i++) free(ctx.links[i].url);
    }
    free(ctx.links);
    free(ctx.footnotes);
    free(ctx.nums);
    yamd_md_free(doc);
    return ok;
}

int yamd_export_docx_file(const char *markdown, size_t len, int strict, const char *path,
                          char *err, size_t err_cap) {
    unsigned char *bytes = NULL;
    size_t bytes_len = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        docx_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_docx(markdown, len, strict, &bytes, &bytes_len, err, err_cap)) return 0;
    ok = yamd_export_write_file((const char *)bytes, bytes_len, path, NULL, NULL, err, err_cap);
    free(bytes);
    return ok;
}

int yamd_export_docx(const char *markdown, size_t len, int strict, unsigned char **out,
                     size_t *out_len, char *err, size_t err_cap) {
    return docx_export_internal(markdown, len, strict, NULL, out, out_len, err, err_cap);
}

int yamd_export_docx_in_dir(const char *markdown, size_t len, int strict,
                            const char *base_dir, unsigned char **out,
                            size_t *out_len, char *err, size_t err_cap) {
    return docx_export_internal(markdown, len, strict, base_dir, out, out_len, err, err_cap);
}

int yamd_export_docx_in_dir_file(const char *markdown, size_t len, int strict,
                                 const char *base_dir, const char *path,
                                 char *err, size_t err_cap) {
    unsigned char *bytes = NULL;
    size_t bytes_len = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        docx_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_docx_in_dir(markdown, len, strict, base_dir, &bytes, &bytes_len, err,
                                 err_cap))
        return 0;
    ok = yamd_export_write_file((const char *)bytes, bytes_len, path, NULL, NULL, err, err_cap);
    free(bytes);
    return ok;
}
