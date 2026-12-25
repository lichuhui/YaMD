#include "service/export_odt.h"
#include "service/i18n.h"

#include "core/md.h"
#include "core/zip.h"
#include "service/export_util.h"
#include "service/io.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct odt_img_item {
    char *url;
    char path[64];
    const char *mime;
    unsigned width;
    unsigned height;
    unsigned char *data;
    size_t size;
} odt_img_item;

typedef struct odt_ctx {
    const yamd_md_node *root;
    const char *base_dir;
    odt_img_item *media;
    int media_count;
    int media_cap;
    yamd_md_buf body;
    yamd_md_buf auto_styles;
    int quote_depth;
    int list_depth;
    int custom_list_id;
    int table_count;
    int footnote_count;
    int image_count;
} odt_ctx;

static void odt_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static void odt_puts(odt_ctx *ctx, const char *s) {
    (void)yamd_md_buf_puts(&ctx->body, s);
}

static void odt_printf(odt_ctx *ctx, const char *fmt, int value) {
    char buf[128];
    snprintf(buf, sizeof buf, fmt, value);
    odt_puts(ctx, buf);
}

static const odt_img_item *odt_embed_image(odt_ctx *ctx, const char *url) {
    yamd_export_image_data im;
    odt_img_item *slot;
    int i;
    if (!ctx || !ctx->base_dir || !url || !url[0]) return NULL;
    for (i = 0; i < ctx->media_count; i++)
        if (strcmp(ctx->media[i].url, url) == 0) return &ctx->media[i];
    if (ctx->media_count >= 512) return NULL;
    if (!yamd_export_load_local_image(ctx->base_dir, url, &im)) return NULL;
    if (ctx->media_count == ctx->media_cap) {
        int next = ctx->media_cap ? ctx->media_cap * 2 : 16;
        odt_img_item *grown =
            (odt_img_item *)realloc(ctx->media, (size_t)next * sizeof *grown);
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
    slot->width = im.width ? im.width : 384;
    slot->height = im.height ? im.height : 288;
    snprintf(slot->path, sizeof slot->path, "Pictures/image%d.%s", ctx->media_count + 1, im.ext);
    ctx->media_count++;
    im.data = NULL;
    yamd_export_image_data_free(&im);
    return slot;
}

static const yamd_md_node *odt_find_footnote(const yamd_md_node *node, const char *label) {
    const yamd_md_node *child;
    if (!node || !label) return NULL;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_FOOTNOTE_DEF && child->label &&
            strcmp(child->label, label) == 0)
            return child;
        {
            const yamd_md_node *hit = odt_find_footnote(child, label);
            if (hit) return hit;
        }
    }
    return NULL;
}

static void odt_inlines(odt_ctx *ctx, const yamd_md_node *node);
static void odt_block(odt_ctx *ctx, const yamd_md_node *node);
static void odt_blocks(odt_ctx *ctx, const yamd_md_node *node);
static void odt_put_simple_text(odt_ctx *ctx, const char *s, size_t len);

static void odt_blocks(odt_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    for (child = node ? node->first_child : NULL; child; child = child->next)
        odt_block(ctx, child);
}

static void odt_span_children(odt_ctx *ctx, const yamd_md_node *node);

static void odt_inline_child(odt_ctx *ctx, const yamd_md_node *child) {
    const char *lit = child->literal ? child->literal : "";
    size_t lit_len = child->literal ? child->literal_len : 0;
    switch (child->type) {
    case YAMD_MD_TEXT:
        yamd_export_xml_escape(&ctx->body, lit, lit_len, 0);
        break;
    case YAMD_MD_SOFTBREAK:
        odt_puts(ctx, " ");
        break;
    case YAMD_MD_LINEBREAK:
        odt_puts(ctx, "<text:line-break/>");
        break;
    case YAMD_MD_CODE:
        odt_puts(ctx, "<text:span text:style-name=\"CodeInline\">");
        yamd_export_xml_escape(&ctx->body, lit, lit_len, 0);
        odt_puts(ctx, "</text:span>");
        break;
    case YAMD_MD_HTML_INLINE:
        yamd_export_xml_escape(&ctx->body, lit, lit_len, 0);
        break;
    case YAMD_MD_MATH_INLINE:
        odt_puts(ctx, "<text:span text:style-name=\"MathInline\">");
        yamd_export_xml_escape(&ctx->body, lit, lit_len, 0);
        odt_puts(ctx, "</text:span>");
        break;
    case YAMD_MD_EMPH:
        odt_puts(ctx, "<text:span text:style-name=\"Emphasis\">");
        odt_span_children(ctx, child);
        odt_puts(ctx, "</text:span>");
        break;
    case YAMD_MD_STRONG:
        odt_puts(ctx, "<text:span text:style-name=\"Strong\">");
        odt_span_children(ctx, child);
        odt_puts(ctx, "</text:span>");
        break;
    case YAMD_MD_DEL:
        odt_puts(ctx, "<text:span text:style-name=\"Strike\">");
        odt_span_children(ctx, child);
        odt_puts(ctx, "</text:span>");
        break;
    case YAMD_MD_HIGHLIGHT:
        odt_puts(ctx, "<text:span text:style-name=\"Highlight\">");
        odt_span_children(ctx, child);
        odt_puts(ctx, "</text:span>");
        break;
    case YAMD_MD_SUB:
        odt_puts(ctx, "<text:span text:style-name=\"Subscript\">");
        odt_put_simple_text(ctx, lit, lit_len);
        odt_puts(ctx, "</text:span>");
        break;
    case YAMD_MD_SUP:
        odt_puts(ctx, "<text:span text:style-name=\"Superscript\">");
        odt_put_simple_text(ctx, lit, lit_len);
        odt_puts(ctx, "</text:span>");
        break;
    case YAMD_MD_FOOTNOTE_REF: {
        const char *label = child->label ? child->label : "";
        const yamd_md_node *def = odt_find_footnote(ctx->root, label);
        if (def) {
            char num[32];
            ctx->footnote_count++;
            snprintf(num, sizeof num, "%d", ctx->footnote_count);
            odt_puts(ctx, "<text:note text:id=\"ftn");
            odt_puts(ctx, num);
            odt_puts(ctx, "\" text:note-class=\"footnote\"><text:note-citation>");
            odt_puts(ctx, num);
            odt_puts(ctx, "</text:note-citation><text:note-body><text:p "
                           "text:style-name=\"Text_20_body\">");
            odt_inlines(ctx, def);
            odt_puts(ctx, "</text:p></text:note-body></text:note>");
        } else {
            odt_puts(ctx, "[^");
            yamd_export_xml_escape(&ctx->body, label, strlen(label), 0);
            odt_puts(ctx, "]");
        }
        break;
    }
    case YAMD_MD_LINK: {
        const char *url = child->url ? child->url : "";
        if (url[0] && yamd_export_url_safe(url)) {
            odt_puts(ctx, "<text:a xlink:type=\"simple\" xlink:href=\"");
            yamd_export_xml_escape(&ctx->body, url, strlen(url), 1);
            odt_puts(ctx, "\">");
            odt_span_children(ctx, child);
            odt_puts(ctx, "</text:a>");
        } else {
            odt_span_children(ctx, child);
        }
        break;
    }
    case YAMD_MD_IMAGE: {
        const char *url = child->url ? child->url : "";
        yamd_md_buf alt;
        yamd_md_buf_init(&alt);
        yamd_export_plain_text(child, &alt);
        if (url[0] && yamd_export_url_safe(url)) {
            const odt_img_item *embedded = odt_embed_image(ctx, url);
            if (embedded) {
                char wbuf[32], hbuf[32];
                double w_in = embedded->width / 96.0;
                double h_in = embedded->height / 96.0;
                if (w_in > 4.0) {
                    h_in *= 4.0 / w_in;
                    w_in = 4.0;
                }
                if (h_in > 4.0) {
                    w_in *= 4.0 / h_in;
                    h_in = 4.0;
                }
                snprintf(wbuf, sizeof wbuf, "%.2fin", w_in);
                snprintf(hbuf, sizeof hbuf, "%.2fin", h_in);
                odt_puts(ctx, "<draw:frame draw:name=\"Image");
                ctx->image_count++;
                odt_printf(ctx, "%d", ctx->image_count);
                odt_puts(ctx, "\" text:anchor-type=\"as-char\" svg:width=\"");
                odt_puts(ctx, wbuf);
                odt_puts(ctx, "\" svg:height=\"");
                odt_puts(ctx, hbuf);
                odt_puts(ctx, "\"><svg:title>");
                yamd_export_xml_escape(&ctx->body, alt.data ? alt.data : "", alt.len, 0);
                odt_puts(ctx, "</svg:title><draw:image xlink:href=\"");
                odt_puts(ctx, embedded->path);
            } else {
                ctx->image_count++;
                odt_puts(ctx, "<draw:frame draw:name=\"Image");
                odt_printf(ctx, "%d", ctx->image_count);
                odt_puts(ctx, "\" text:anchor-type=\"as-char\" svg:width=\"4in\" svg:height=\"3in\">"
                               "<svg:title>");
                yamd_export_xml_escape(&ctx->body, alt.data ? alt.data : "", alt.len, 0);
                odt_puts(ctx, "</svg:title><draw:image xlink:href=\"");
                yamd_export_xml_escape(&ctx->body, url, strlen(url), 1);
            }
            odt_puts(ctx, "\" xlink:type=\"simple\" xlink:show=\"embed\" "
                           "xlink:actuate=\"onLoad\"/></draw:frame>");
        } else {
            odt_puts(ctx, "[Image");
            if (alt.len) {
                odt_puts(ctx, ": ");
                yamd_export_xml_escape(&ctx->body, alt.data ? alt.data : "", alt.len, 0);
            }
            odt_puts(ctx, "]");
        }
        yamd_md_buf_free(&alt);
        break;
    }
    default:
        odt_span_children(ctx, child);
        break;
    }
}

static void odt_span_children(odt_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    if (!node) return;
    for (child = node->first_child; child; child = child->next)
        odt_inline_child(ctx, child);
}

static void odt_inlines(odt_ctx *ctx, const yamd_md_node *node) {
    odt_span_children(ctx, node);
}

static void odt_put_simple_text(odt_ctx *ctx, const char *s, size_t len) {
    yamd_export_xml_escape(&ctx->body, s, len, 0);
}

static void odt_code_lines(odt_ctx *ctx, const char *s, size_t len) {
    size_t pos = 0;
    int emitted = 0;
    if (!s) s = "";
    while (pos < len) {
        size_t end = pos, line_len, i = 0;
        size_t line_start;
        while (end < len && s[end] != '\n') end++;
        line_start = pos;
        line_len = end - pos;
        if (line_len > 0 && s[line_start + line_len - 1] == '\r') line_len--;
        odt_puts(ctx, "<text:p text:style-name=\"Preformatted_20_Text\">");
        while (i < line_len) {
            if (s[line_start + i] == ' ') {
                size_t n = 1;
                while (i + n < line_len && s[line_start + i + n] == ' ') n++;
                if (n == 1 && i > 0 && i + 1 < line_len) {
                    odt_puts(ctx, " ");
                } else if (n > 1) {
                    char buf[64];
                    snprintf(buf, sizeof buf, "<text:s text:c=\"%d\"/>", (int)n);
                    odt_puts(ctx, buf);
                } else {
                    odt_puts(ctx, "<text:s/>");
                }
                i += n;
            } else if (s[line_start + i] == '\t') {
                odt_puts(ctx, "<text:tab/>");
                i++;
            } else {
                size_t start = i;
                while (i < line_len && s[line_start + i] != ' ' && s[line_start + i] != '\t')
                    i++;
                odt_put_simple_text(ctx, s + line_start + start, i - start);
            }
        }
        odt_puts(ctx, "</text:p>");
        emitted = 1;
        pos = end < len ? end + 1 : len;
    }
    if (!emitted) odt_puts(ctx, "<text:p text:style-name=\"Preformatted_20_Text\"/>");
}

static void odt_heading(odt_ctx *ctx, const yamd_md_node *node) {
    char style[16];
    int level = node->level < 1 ? 1 : node->level > 6 ? 6 : node->level;
    snprintf(style, sizeof style, "Heading%d", level);
    odt_puts(ctx, "<text:h text:style-name=\"");
    odt_puts(ctx, style);
    odt_puts(ctx, "\" text:outline-level=\"");
    odt_printf(ctx, "%d", level);
    odt_puts(ctx, "\">");
    odt_inlines(ctx, node);
    odt_puts(ctx, "</text:h>");
}

static void odt_rule(odt_ctx *ctx) {
    odt_puts(ctx, "<text:p text:style-name=\"Horizontal_20_Line\"/>");
}

static void odt_toc(odt_ctx *ctx) {
    odt_puts(ctx,
             "<text:table-of-content text:name=\"Table of Contents\">"
             "<text:table-of-content-source text:outline-level=\"3\">"
             "<text:index-title-template text:style-name=\"Contents_20_Heading\">"
             "Table of Contents</text:index-title-template>"
             "</text:table-of-content-source>"
             "<text:index-body><text:index-title text:name=\"Table of Contents_Head\">"
             "<text:p text:style-name=\"Contents_20_Heading\">Table of Contents</text:p>"
             "</text:index-title></text:index-body></text:table-of-content>");
}

static const char *odt_custom_list_style(odt_ctx *ctx, int start, int depth) {
    static char name[32];
    int lvl;
    ctx->custom_list_id++;
    snprintf(name, sizeof name, "L%d", ctx->custom_list_id);
    (void)yamd_md_buf_puts(&ctx->auto_styles, "<text:list-style style:name=\"");
    (void)yamd_md_buf_puts(&ctx->auto_styles, name);
    (void)yamd_md_buf_puts(&ctx->auto_styles, "\">\n");
    for (lvl = 1; lvl <= 10; lvl++) {
        char buf[256];
        int value = lvl == depth + 1 ? start : 1;
        snprintf(buf, sizeof buf,
                 "<text:list-level-style-number text:level=\"%d\" style:num-format=\"1\" "
                 "style:num-suffix=\".\" text:start-value=\"%d\">"
                 "<style:list-level-properties text:space-before=\"%dpt\" "
                 "text:min-label-width=\"18pt\"/></text:list-level-style-number>\n",
                 lvl, value, (lvl - 1) * 18);
        (void)yamd_md_buf_puts(&ctx->auto_styles, buf);
    }
    (void)yamd_md_buf_puts(&ctx->auto_styles, "</text:list-style>\n");
    return name;
}

static void odt_list(odt_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *item;
    int depth = ctx->list_depth;
    const char *style;
    if (node->ordered) {
        if (node->list_start != 1 && node->list_start > 0)
            style = odt_custom_list_style(ctx, node->list_start, depth);
        else
            style = "ListNumber";
    } else {
        style = "ListBullet";
    }
    odt_puts(ctx, "<text:list text:style-name=\"");
    odt_puts(ctx, style);
    odt_puts(ctx, "\">");
    ctx->list_depth = depth + 1;
    for (item = node->first_child; item; item = item->next) {
        const yamd_md_node *sub;
        int first_para = 1;
        if (item->type != YAMD_MD_ITEM) continue;
        odt_puts(ctx, "<text:list-item>");
        for (sub = item->first_child; sub; sub = sub->next) {
            if (sub->type == YAMD_MD_PARAGRAPH) {
                odt_puts(ctx, "<text:p text:style-name=\"Text_20_body\">");
                if (item->task && first_para) {
                    const char *mk = item->task == 2 ? "[x] " : "[ ] ";
                    odt_put_simple_text(ctx, mk, strlen(mk));
                }
                first_para = 0;
                odt_inlines(ctx, sub);
                odt_puts(ctx, "</text:p>");
            } else if (sub->type == YAMD_MD_LIST) {
                odt_list(ctx, sub);
            } else {
                odt_block(ctx, sub);
            }
        }
        if (first_para && item->task) {
            const char *mk = item->task == 2 ? "[x] " : "[ ] ";
            odt_puts(ctx, "<text:p text:style-name=\"Text_20_body\">");
            odt_put_simple_text(ctx, mk, strlen(mk));
            odt_puts(ctx, "</text:p>");
        }
        odt_puts(ctx, "</text:list-item>");
    }
    ctx->list_depth = depth;
    odt_puts(ctx, "</text:list>");
}

static void odt_table(odt_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *row, *cell, *first_row = node->first_child;
    int cols = node->columns, in_header = 0;
    if (cols <= 0 && first_row) {
        for (cell = first_row->first_child; cell; cell = cell->next) cols++;
    }
    if (cols <= 0) cols = 1;
    if (cols > 32) cols = 32;
    ctx->table_count++;
    odt_puts(ctx, "<table:table table:name=\"Table");
    odt_printf(ctx, "%d", ctx->table_count);
    odt_puts(ctx, "\" table:style-name=\"Table1\"><table:table-column "
                   "table:style-name=\"TableColumn\" table:number-columns-repeated=\"");
    odt_printf(ctx, "%d", cols);
    odt_puts(ctx, "\"/>");
    for (row = node->first_child; row; row = row->next) {
        if (row->type != YAMD_MD_TABLE_ROW) continue;
        if (row->header && !in_header) {
            odt_puts(ctx, "<table:table-header-rows>");
            in_header = 1;
        } else if (!row->header && in_header) {
            odt_puts(ctx, "</table:table-header-rows>");
            in_header = 0;
        }
        odt_puts(ctx, "<table:table-row>");
        for (cell = row->first_child; cell; cell = cell->next) {
            const char *pstyle = cell->align == 2 ? "TableCenter"
                                 : cell->align == 3 ? "TableRight"
                                                    : "TableLeft";
            odt_puts(ctx, "<table:table-cell table:style-name=\"TableCell\" "
                           "office:value-type=\"string\"><text:p text:style-name=\"");
            odt_puts(ctx, pstyle);
            odt_puts(ctx, "\">");
            if (row->header) odt_puts(ctx, "<text:span text:style-name=\"Strong\">");
            odt_inlines(ctx, cell);
            if (row->header) odt_puts(ctx, "</text:span>");
            odt_puts(ctx, "</text:p></table:table-cell>");
        }
        odt_puts(ctx, "</table:table-row>");
    }
    if (in_header) odt_puts(ctx, "</table:table-header-rows>");
    odt_puts(ctx, "</table:table>");
}

static void odt_block(odt_ctx *ctx, const yamd_md_node *node) {
    switch (node->type) {
    case YAMD_MD_PARAGRAPH:
        odt_puts(ctx, "<text:p text:style-name=\"");
        odt_puts(ctx, ctx->quote_depth > 0 ? "Quotations" : "Text_20_body");
        odt_puts(ctx, "\">");
        odt_inlines(ctx, node);
        odt_puts(ctx, "</text:p>");
        break;
    case YAMD_MD_HEADING:
        odt_heading(ctx, node);
        break;
    case YAMD_MD_THEMATIC_BREAK:
        odt_rule(ctx);
        break;
    case YAMD_MD_CODE_BLOCK:
    case YAMD_MD_HTML_BLOCK:
    case YAMD_MD_DIAGRAM_BLOCK:
        odt_code_lines(ctx, node->literal ? node->literal : "",
                       node->literal ? node->literal_len : 0);
        break;
    case YAMD_MD_FRONT_MATTER:
    case YAMD_MD_FOOTNOTE_DEF:
        break;
    case YAMD_MD_TOC:
        odt_toc(ctx);
        break;
    case YAMD_MD_MATH_BLOCK: {
        const char *s = node->literal ? node->literal : "";
        size_t len = node->literal ? node->literal_len : 0;
        while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) len--;
        odt_puts(ctx, "<text:p text:style-name=\"MathBlock\">");
        odt_put_simple_text(ctx, s, len);
        odt_puts(ctx, "</text:p>");
        break;
    }
    case YAMD_MD_TABLE:
        odt_table(ctx, node);
        break;
    case YAMD_MD_BLOCK_QUOTE:
        ctx->quote_depth++;
        if (node->admonition) {
            static const char *const k_titles[] = { "Note", "Tip", "Important", "Warning",
                                                    "Caution" };
            int kind = node->admonition >= 1 && node->admonition <= 5 ? node->admonition : 1;
            odt_puts(ctx, "<text:p text:style-name=\"Quotations\"><text:span "
                           "text:style-name=\"Strong\">");
            odt_put_simple_text(ctx, k_titles[kind - 1], strlen(k_titles[kind - 1]));
            odt_puts(ctx, ":</text:span></text:p>");
        }
        odt_blocks(ctx, node);
        ctx->quote_depth--;
        break;
    case YAMD_MD_LIST:
        odt_list(ctx, node);
        break;
    case YAMD_MD_ITEM:
        odt_blocks(ctx, node);
        break;
    default:
        break;
    }
}

static const char k_odt_styles_a[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<office:document-styles xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
    "xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" "
    "xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\" "
    "xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\" "
    "xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\" "
    "xmlns:table=\"urn:oasis:names:tc:opendocument:xmlns:table:1.0\" "
    "xmlns:xlink=\"http://www.w3.org/1999/xlink\" office:version=\"1.2\">\n"
    "<office:font-face-decls>"
    "<style:font-face style:name=\"Liberation Serif\" svg:font-family=\"'Liberation Serif'\" "
    "style:font-family-generic=\"roman\"/>"
    "<style:font-face style:name=\"Liberation Mono\" svg:font-family=\"'Liberation Mono'\" "
    "style:font-family-generic=\"modern\" style:font-pitch=\"fixed\"/>"
    "</office:font-face-decls>\n"
    "<office:styles>\n"
    "<style:default-style style:family=\"paragraph\"><style:paragraph-properties "
    "fo:line-height=\"130%\"/><style:text-properties style:font-name=\"Liberation Serif\" "
    "fo:font-size=\"11pt\"/></style:default-style>\n"
    "<style:style style:name=\"Standard\" style:family=\"paragraph\" style:class=\"text\"/>\n"
    "<style:style style:name=\"Text_20_body\" style:display-name=\"Text body\" "
    "style:family=\"paragraph\" style:parent-style-name=\"Standard\" style:class=\"text\"/>\n"
    "<style:style style:name=\"Heading\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Standard\" style:next-style-name=\"Text_20_body\" "
    "style:default-outline-level=\"1\" style:class=\"chapter\"><style:paragraph-properties "
    "fo:margin-top=\"0.35in\" fo:margin-bottom=\"0.12in\"/><style:text-properties "
    "fo:font-weight=\"bold\"/></style:style>\n"
    "<style:style style:name=\"Heading1\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Heading\" style:default-outline-level=\"1\"><style:text-properties "
    "fo:font-size=\"18pt\"/></style:style>\n"
    "<style:style style:name=\"Heading2\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Heading\" style:default-outline-level=\"2\"><style:text-properties "
    "fo:font-size=\"15pt\"/></style:style>\n"
    "<style:style style:name=\"Heading3\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Heading\" style:default-outline-level=\"3\"><style:text-properties "
    "fo:font-size=\"13pt\"/></style:style>\n"
    "<style:style style:name=\"Heading4\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Heading\" style:default-outline-level=\"4\"><style:text-properties "
    "fo:font-size=\"12pt\"/></style:style>\n"
    "<style:style style:name=\"Heading5\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Heading\" style:default-outline-level=\"5\"><style:text-properties "
    "fo:font-size=\"11pt\"/></style:style>\n"
    "<style:style style:name=\"Heading6\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Heading\" style:default-outline-level=\"6\"><style:text-properties ";

static const char k_odt_styles_b[] =
    "fo:font-size=\"11pt\"/></style:style>\n"
    "<style:style style:name=\"Quotations\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Standard\"><style:paragraph-properties fo:margin-left=\"0.5in\" "
    "fo:margin-top=\"0.1in\" fo:margin-bottom=\"0.1in\" fo:border-left=\"0.035in solid #cccccc\" "
    "fo:padding-left=\"0.1in\"/></style:style>\n"
    "<style:style style:name=\"Preformatted_20_Text\" style:display-name=\"Preformatted Text\" "
    "style:family=\"paragraph\" style:parent-style-name=\"Standard\"><style:paragraph-properties "
    "fo:background-color=\"#f5f5f5\" fo:margin-top=\"0.05in\" fo:margin-bottom=\"0.05in\"/>"
    "<style:text-properties style:font-name=\"Liberation Mono\" fo:font-size=\"9pt\"/>"
    "</style:style>\n"
    "<style:style style:name=\"MathBlock\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Standard\"><style:paragraph-properties fo:text-align=\"center\"/>"
    "<style:text-properties style:font-name=\"Liberation Mono\" fo:font-size=\"10pt\"/>"
    "</style:style>\n"
    "<style:style style:name=\"TableText\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Standard\"/>\n"
    "<style:style style:name=\"TableLeft\" style:family=\"paragraph\" "
    "style:parent-style-name=\"TableText\"><style:paragraph-properties fo:text-align=\"left\"/>"
    "</style:style>\n"
    "<style:style style:name=\"TableCenter\" style:family=\"paragraph\" "
    "style:parent-style-name=\"TableText\"><style:paragraph-properties "
    "fo:text-align=\"center\"/></style:style>\n"
    "<style:style style:name=\"TableRight\" style:family=\"paragraph\" "
    "style:parent-style-name=\"TableText\"><style:paragraph-properties "
    "fo:text-align=\"right\"/></style:style>\n"
    "<style:style style:name=\"Horizontal_20_Line\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Standard\"><style:paragraph-properties "
    "fo:border-bottom=\"0.02in solid #000000\"/></style:style>\n"
    "<style:style style:name=\"Contents_20_Heading\" style:family=\"paragraph\" "
    "style:parent-style-name=\"Standard\"><style:text-properties fo:font-weight=\"bold\"/>"
    "</style:style>\n"
    "<style:style style:name=\"Emphasis\" style:family=\"text\"><style:text-properties "
    "fo:font-style=\"italic\"/></style:style>\n"
    "<style:style style:name=\"Strong\" style:family=\"text\"><style:text-properties "
    "fo:font-weight=\"bold\"/></style:style>\n"
    "<style:style style:name=\"Strike\" style:family=\"text\"><style:text-properties "
    "style:text-line-through-style=\"solid\"/></style:style>\n"
    "<style:style style:name=\"Highlight\" style:family=\"text\"><style:text-properties "
    "fo:background-color=\"#ffff00\"/></style:style>\n"
    "<style:style style:name=\"Subscript\" style:family=\"text\"><style:text-properties "
    "style:text-position=\"sub 58%\"/></style:style>\n"
    "<style:style style:name=\"Superscript\" style:family=\"text\"><style:text-properties "
    "style:text-position=\"super 58%\"/></style:style>\n"
    "<style:style style:name=\"CodeInline\" style:family=\"text\"><style:text-properties ";

static const char k_odt_styles_c[] =
    "style:font-name=\"Liberation Mono\" fo:font-size=\"10pt\" fo:background-color=\"#f0f0f0\"/>"
    "</style:style>\n"
    "<style:style style:name=\"MathInline\" style:family=\"text\"><style:text-properties "
    "fo:font-style=\"italic\"/></style:style>\n"
    "<style:style style:name=\"Table1\" style:family=\"table\"><style:table-properties "
    "style:width=\"6.5in\" table:align=\"margins\"/></style:style>\n"
    "<style:style style:name=\"TableColumn\" style:family=\"table-column\">"
    "<style:table-column-properties style:column-width=\"2.16in\"/></style:style>\n"
    "<style:style style:name=\"TableCell\" style:family=\"table-cell\">"
    "<style:table-cell-properties fo:border=\"0.02in solid #000000\" fo:padding=\"0.05in\"/>"
    "</style:style>\n"
    "<text:list-style style:name=\"ListBullet\">\n"
    "<text:list-level-style-bullet text:level=\"1\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"0pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "<text:list-level-style-bullet text:level=\"2\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"18pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "<text:list-level-style-bullet text:level=\"3\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"36pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "<text:list-level-style-bullet text:level=\"4\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"54pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "<text:list-level-style-bullet text:level=\"5\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"72pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "<text:list-level-style-bullet text:level=\"6\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"90pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "<text:list-level-style-bullet text:level=\"7\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"108pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "<text:list-level-style-bullet text:level=\"8\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"126pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "<text:list-level-style-bullet text:level=\"9\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"144pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "<text:list-level-style-bullet text:level=\"10\" text:bullet-char=\"\xe2\x80\xa2\">"
    "<style:list-level-properties text:space-before=\"162pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-bullet>\n"
    "</text:list-style>\n"
    "<text:list-style style:name=\"ListNumber\">\n";

static const char k_odt_styles_d[] =
    "<text:list-level-style-number text:level=\"1\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"0pt\" text:min-label-width=\"18pt\"/></text:list-level-style-number>\n"
    "<text:list-level-style-number text:level=\"2\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"18pt\" text:min-label-width=\"18pt\"/></text:list-level-style-number>\n"
    "<text:list-level-style-number text:level=\"3\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"36pt\" text:min-label-width=\"18pt\"/></text:list-level-style-number>\n"
    "<text:list-level-style-number text:level=\"4\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"54pt\" text:min-label-width=\"18pt\"/></text:list-level-style-number>\n"
    "<text:list-level-style-number text:level=\"5\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"72pt\" text:min-label-width=\"18pt\"/></text:list-level-style-number>\n"
    "<text:list-level-style-number text:level=\"6\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"90pt\" text:min-label-width=\"18pt\"/></text:list-level-style-number>\n"
    "<text:list-level-style-number text:level=\"7\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"108pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-number>\n"
    "<text:list-level-style-number text:level=\"8\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"126pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-number>\n"
    "<text:list-level-style-number text:level=\"9\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"144pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-number>\n"
    "<text:list-level-style-number text:level=\"10\" style:num-format=\"1\" "
    "style:num-suffix=\".\" text:start-value=\"1\"><style:list-level-properties "
    "text:space-before=\"162pt\" text:min-label-width=\"18pt\"/>"
    "</text:list-level-style-number>\n"
    "</text:list-style>\n"
    "</office:styles>\n"
    "<office:automatic-styles><style:page-layout style:name=\"pm1\">"
    "<style:page-layout-properties fo:page-width=\"8.268in\" fo:page-height=\"11.693in\" "
    "style:print-orientation=\"portrait\" fo:margin-top=\"0.787in\" fo:margin-bottom=\"0.787in\" "
    "fo:margin-left=\"0.787in\" fo:margin-right=\"0.787in\"/></style:page-layout>"
    "</office:automatic-styles>\n"
    "<office:master-styles><style:master-page style:name=\"Standard\" "
    "style:page-layout-name=\"pm1\"/></office:master-styles>\n"
    "</office:document-styles>\n";

static const char k_odt_mimetype[] = "application/vnd.oasis.opendocument.text";

static const char k_odt_manifest[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<manifest:manifest xmlns:manifest=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\" "
    "manifest:version=\"1.2\">\n"
    "<manifest:file-entry manifest:full-path=\"/\" "
    "manifest:media-type=\"application/vnd.oasis.opendocument.text\"/>\n"
    "<manifest:file-entry manifest:full-path=\"content.xml\" manifest:media-type=\"text/xml\"/>\n"
    "<manifest:file-entry manifest:full-path=\"styles.xml\" manifest:media-type=\"text/xml\"/>\n"
    "<manifest:file-entry manifest:full-path=\"meta.xml\" manifest:media-type=\"text/xml\"/>\n"
    "</manifest:manifest>\n";

static const char k_odt_meta[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<office:document-meta xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
    "xmlns:meta=\"urn:oasis:names:tc:opendocument:xmlns:meta:1.0\" "
    "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" office:version=\"1.2\">\n"
    "<office:meta><meta:generator>YaMD</meta:generator><dc:title>Document</dc:title>"
    "<dc:creator>YaMD</dc:creator></office:meta>\n"
    "</office:document-meta>\n";

static int odt_export_internal(const char *markdown, size_t len, int strict,
                               const char *base_dir, unsigned char **out,
                               size_t *out_len, char *err, size_t err_cap) {
    static const char k_manifest_end[] = "</manifest:manifest>\n";
    yamd_md_options mopts;
    yamd_md_document *doc = NULL;
    odt_ctx ctx;
    yamd_md_buf content, styles, manifest;
    yamd_zip *zip = NULL;
    int ok = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len) {
        odt_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!markdown && len) {
        odt_error(err, err_cap, "invalid markdown");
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
        odt_error(err, err_cap, "cannot parse markdown");
        return 0;
    }
    yamd_md_settle(doc);
    memset(&ctx, 0, sizeof ctx);
    ctx.base_dir = base_dir;
    ctx.root = yamd_md_root_const(doc);
    yamd_md_buf_init(&ctx.body);
    yamd_md_buf_init(&ctx.auto_styles);
    if (ctx.root) odt_blocks(&ctx, ctx.root);

    yamd_md_buf_init(&styles);
    (void)yamd_md_buf_append(&styles, k_odt_styles_a, sizeof k_odt_styles_a - 1);
    (void)yamd_md_buf_append(&styles, k_odt_styles_b, sizeof k_odt_styles_b - 1);
    (void)yamd_md_buf_append(&styles, k_odt_styles_c, sizeof k_odt_styles_c - 1);
    (void)yamd_md_buf_append(&styles, k_odt_styles_d, sizeof k_odt_styles_d - 1);
    yamd_md_buf_init(&content);
    (void)yamd_md_buf_puts(
        &content,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<office:document-content xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
        "xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" "
        "xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\" "
        "xmlns:table=\"urn:oasis:names:tc:opendocument:xmlns:table:1.0\" "
        "xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\" "
        "xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\" "
        "xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
        "xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\" "
        "office:version=\"1.2\">\n<office:automatic-styles>");
    if (ctx.auto_styles.data && ctx.auto_styles.len)
        (void)yamd_md_buf_append(&content, ctx.auto_styles.data, ctx.auto_styles.len);
    (void)yamd_md_buf_puts(&content, "</office:automatic-styles>\n<office:body><office:text>");
    if (ctx.body.data && ctx.body.len)
        (void)yamd_md_buf_append(&content, ctx.body.data, ctx.body.len);
    (void)yamd_md_buf_puts(&content, "</office:text></office:body>\n</office:document-content>\n");

    yamd_md_buf_init(&manifest);
    {
        const char *end_tag = strstr(k_odt_manifest, k_manifest_end);
        size_t prefix_len = end_tag ? (size_t)(end_tag - k_odt_manifest)
                                    : strlen(k_odt_manifest);
        int m;
        (void)yamd_md_buf_append(&manifest, k_odt_manifest, prefix_len);
        for (m = 0; m < ctx.media_count; m++) {
            (void)yamd_md_buf_puts(&manifest, "<manifest:file-entry manifest:full-path=\"");
            (void)yamd_md_buf_puts(&manifest, ctx.media[m].path);
            (void)yamd_md_buf_puts(&manifest, "\" manifest:media-type=\"");
            (void)yamd_md_buf_puts(&manifest, ctx.media[m].mime);
            (void)yamd_md_buf_puts(&manifest, "\"/>\n");
        }
        (void)yamd_md_buf_puts(&manifest, k_manifest_end);
    }

    zip = yamd_zip_create();
    if (!zip) {
        odt_error(err, err_cap, "out of memory");
        goto cleanup;
    }
    ok = yamd_zip_add(zip, "mimetype", k_odt_mimetype, sizeof k_odt_mimetype - 1) &&
         yamd_zip_add(zip, "META-INF/manifest.xml", manifest.data ? manifest.data : "",
                      manifest.len) &&
         yamd_zip_add(zip, "content.xml", content.data ? content.data : "", content.len) &&
         yamd_zip_add(zip, "styles.xml", styles.data ? styles.data : "", styles.len) &&
         yamd_zip_add(zip, "meta.xml", k_odt_meta, sizeof k_odt_meta - 1);
    {
        int m;
        for (m = 0; ok && m < ctx.media_count; m++)
            ok = yamd_zip_add(zip, ctx.media[m].path, ctx.media[m].data, ctx.media[m].size);
    }
    if (ok) ok = yamd_zip_finish(zip, out, out_len);
    if (!ok) {
        odt_error(err, err_cap, "cannot create package");
        if (out) *out = NULL;
        if (out_len) *out_len = 0;
    }

cleanup:
    yamd_zip_free(zip);
    yamd_md_buf_free(&manifest);
    yamd_md_buf_free(&styles);
    yamd_md_buf_free(&content);
    {
        int m;
        for (m = 0; m < ctx.media_count; m++) {
            free(ctx.media[m].url);
            free(ctx.media[m].data);
        }
        free(ctx.media);
    }
    yamd_md_buf_free(&ctx.auto_styles);
    yamd_md_buf_free(&ctx.body);
    yamd_md_free(doc);
    return ok;
}

int yamd_export_odt_file(const char *markdown, size_t len, int strict, const char *path,
                         char *err, size_t err_cap) {
    unsigned char *bytes = NULL;
    size_t bytes_len = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        odt_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_odt(markdown, len, strict, &bytes, &bytes_len, err, err_cap)) return 0;
    ok = yamd_export_write_file((const char *)bytes, bytes_len, path, NULL, NULL, err, err_cap);
    free(bytes);
    return ok;
}

int yamd_export_odt(const char *markdown, size_t len, int strict, unsigned char **out,
                    size_t *out_len, char *err, size_t err_cap) {
    return odt_export_internal(markdown, len, strict, NULL, out, out_len, err, err_cap);
}

int yamd_export_odt_in_dir(const char *markdown, size_t len, int strict,
                           const char *base_dir, unsigned char **out,
                           size_t *out_len, char *err, size_t err_cap) {
    return odt_export_internal(markdown, len, strict, base_dir, out, out_len, err, err_cap);
}

int yamd_export_odt_in_dir_file(const char *markdown, size_t len, int strict,
                                const char *base_dir, const char *path,
                                char *err, size_t err_cap) {
    unsigned char *bytes = NULL;
    size_t bytes_len = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        odt_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_odt_in_dir(markdown, len, strict, base_dir, &bytes, &bytes_len, err,
                                err_cap))
        return 0;
    ok = yamd_export_write_file((const char *)bytes, bytes_len, path, NULL, NULL, err, err_cap);
    free(bytes);
    return ok;
}
