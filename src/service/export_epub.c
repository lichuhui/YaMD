#include "service/export_epub.h"
#include "service/i18n.h"

#include "core/md.h"
#include "core/zip.h"
#include "service/export_util.h"
#include "service/io.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct epub_fn {
    int number;
    int chapter;
    const yamd_md_node *def;
} epub_fn;

typedef struct epub_heading {
    int level;
    int id;
    int chapter;
    char *title;
} epub_heading;

typedef struct epub_chapter {
    yamd_md_buf body;
    char *title;
    int finished;
} epub_chapter;

typedef struct epub_img_item {
    char *url;
    char path[64];
    char ext[8];
    const char *mime;
    unsigned char *data;
    size_t size;
} epub_img_item;

typedef struct epub_ctx {
    const yamd_md_node *root;
    const char *base_dir;
    epub_img_item *media;
    int media_count;
    int media_cap;
    char *book_title;
    epub_chapter *chapters;
    int chapter_count;
    int chapter_cap;
    int current;
    epub_heading *headings;
    int heading_count;
    int heading_cap;
    epub_fn *fns;
    int fn_count;
    int fn_cap;
    int image_count;
} epub_ctx;

static void epub_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static yamd_md_buf *epub_body(epub_ctx *ctx) {
    return &ctx->chapters[ctx->current].body;
}

static void epub_puts(epub_ctx *ctx, const char *s) {
    (void)yamd_md_buf_puts(epub_body(ctx), s);
}

static void epub_printf(epub_ctx *ctx, const char *fmt, int value) {
    char buf[128];
    snprintf(buf, sizeof buf, fmt, value);
    epub_puts(ctx, buf);
}

static char *epub_strdup(const char *s, size_t len) {
    char *copy = (char *)malloc(len + 1);
    if (!copy) return NULL;
    if (len) memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

static const yamd_md_node *epub_find_footnote(const yamd_md_node *node, const char *label) {
    const yamd_md_node *child;
    if (!node || !label) return NULL;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_FOOTNOTE_DEF && child->label &&
            strcmp(child->label, label) == 0)
            return child;
        {
            const yamd_md_node *hit = epub_find_footnote(child, label);
            if (hit) return hit;
        }
    }
    return NULL;
}

static const yamd_md_node *epub_first_heading(const yamd_md_node *node) {
    const yamd_md_node *child;
    if (!node) return NULL;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_HEADING) return child;
        {
            const yamd_md_node *hit = epub_first_heading(child);
            if (hit) return hit;
        }
    }
    return NULL;
}

static int epub_start_chapter(epub_ctx *ctx) {
    epub_chapter *ch;
    if (ctx->chapter_count == ctx->chapter_cap) {
        int next = ctx->chapter_cap ? ctx->chapter_cap * 2 : 8;
        epub_chapter *grown =
            (epub_chapter *)realloc(ctx->chapters, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->chapters = grown;
        ctx->chapter_cap = next;
    }
    ch = &ctx->chapters[ctx->chapter_count];
    memset(ch, 0, sizeof *ch);
    yamd_md_buf_init(&ch->body);
    ctx->current = ctx->chapter_count;
    ctx->chapter_count++;
    return 1;
}

static int epub_add_fn(epub_ctx *ctx, const yamd_md_node *def) {
    if (ctx->fn_count == ctx->fn_cap) {
        int next = ctx->fn_cap ? ctx->fn_cap * 2 : 8;
        epub_fn *grown = (epub_fn *)realloc(ctx->fns, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->fns = grown;
        ctx->fn_cap = next;
    }
    ctx->fns[ctx->fn_count].number = ctx->fn_count + 1;
    ctx->fns[ctx->fn_count].chapter = ctx->current;
    ctx->fns[ctx->fn_count].def = def;
    ctx->fn_count++;
    return ctx->fn_count;
}

static int epub_add_heading(epub_ctx *ctx, int level, const char *title, size_t title_len) {
    epub_heading *h;
    if (ctx->heading_count == ctx->heading_cap) {
        int next = ctx->heading_cap ? ctx->heading_cap * 2 : 8;
        epub_heading *grown =
            (epub_heading *)realloc(ctx->headings, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        ctx->headings = grown;
        ctx->heading_cap = next;
    }
    h = &ctx->headings[ctx->heading_count];
    h->level = level < 1 ? 1 : level > 6 ? 6 : level;
    h->id = ctx->heading_count + 1;
    h->chapter = ctx->current;
    h->title = epub_strdup(title, title_len);
    if (!h->title) return 0;
    ctx->heading_count++;
    return h->id;
}

static void epub_inlines(epub_ctx *ctx, const yamd_md_node *node);
static void epub_block(epub_ctx *ctx, const yamd_md_node *node);
static void epub_blocks(epub_ctx *ctx, const yamd_md_node *node);

static void epub_blocks(epub_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    for (child = node ? node->first_child : NULL; child; child = child->next)
        epub_block(ctx, child);
}

static const epub_img_item *epub_embed_image(epub_ctx *ctx, const char *url) {
    yamd_export_image_data im;
    epub_img_item *slot;
    int i;
    if (!ctx || !ctx->base_dir || !url || !url[0]) return NULL;
    for (i = 0; i < ctx->media_count; i++)
        if (strcmp(ctx->media[i].url, url) == 0) return &ctx->media[i];
    if (ctx->media_count >= 512) return NULL;
    if (!yamd_export_load_local_image(ctx->base_dir, url, &im)) return NULL;
    if (ctx->media_count == ctx->media_cap) {
        int next = ctx->media_cap ? ctx->media_cap * 2 : 16;
        epub_img_item *grown =
            (epub_img_item *)realloc(ctx->media, (size_t)next * sizeof *grown);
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
    memcpy(slot->ext, im.ext, sizeof slot->ext);
    snprintf(slot->path, sizeof slot->path, "images/image%d.%s", ctx->media_count + 1, im.ext);
    ctx->media_count++;
    im.data = NULL;
    yamd_export_image_data_free(&im);
    return slot;
}

static void epub_inline_children(epub_ctx *ctx, const yamd_md_node *node);

static void epub_inline_child(epub_ctx *ctx, const yamd_md_node *child) {
    const char *lit = child->literal ? child->literal : "";
    size_t lit_len = child->literal ? child->literal_len : 0;
    switch (child->type) {
    case YAMD_MD_TEXT:
        yamd_export_xml_escape(epub_body(ctx), lit, lit_len, 0);
        break;
    case YAMD_MD_SOFTBREAK:
        epub_puts(ctx, "\n");
        break;
    case YAMD_MD_LINEBREAK:
        epub_puts(ctx, "<br/>");
        break;
    case YAMD_MD_CODE:
        epub_puts(ctx, "<code>");
        yamd_export_xml_escape(epub_body(ctx), lit, lit_len, 0);
        epub_puts(ctx, "</code>");
        break;
    case YAMD_MD_HTML_INLINE:
        yamd_export_xml_escape(epub_body(ctx), lit, lit_len, 0);
        break;
    case YAMD_MD_MATH_INLINE:
        epub_puts(ctx, "<code class=\"math\">");
        yamd_export_xml_escape(epub_body(ctx), lit, lit_len, 0);
        epub_puts(ctx, "</code>");
        break;
    case YAMD_MD_EMPH:
        epub_puts(ctx, "<em>");
        epub_inline_children(ctx, child);
        epub_puts(ctx, "</em>");
        break;
    case YAMD_MD_STRONG:
        epub_puts(ctx, "<strong>");
        epub_inline_children(ctx, child);
        epub_puts(ctx, "</strong>");
        break;
    case YAMD_MD_DEL:
        epub_puts(ctx, "<del>");
        epub_inline_children(ctx, child);
        epub_puts(ctx, "</del>");
        break;
    case YAMD_MD_HIGHLIGHT:
        epub_puts(ctx, "<mark>");
        epub_inline_children(ctx, child);
        epub_puts(ctx, "</mark>");
        break;
    case YAMD_MD_SUB:
        epub_puts(ctx, "<sub>");
        yamd_export_xml_escape(epub_body(ctx), lit, lit_len, 0);
        epub_puts(ctx, "</sub>");
        break;
    case YAMD_MD_SUP:
        epub_puts(ctx, "<sup>");
        yamd_export_xml_escape(epub_body(ctx), lit, lit_len, 0);
        epub_puts(ctx, "</sup>");
        break;
    case YAMD_MD_FOOTNOTE_REF: {
        const char *label = child->label ? child->label : "";
        const yamd_md_node *def = epub_find_footnote(ctx->root, label);
        if (def) {
            int id = epub_add_fn(ctx, def);
            if (id > 0) {
                epub_puts(ctx, "<sup><a id=\"fnref");
                epub_printf(ctx, "%d", id);
                epub_puts(ctx, "\" href=\"#fn");
                epub_printf(ctx, "%d", id);
                epub_puts(ctx, "\" epub:type=\"noteref\">[");
                epub_printf(ctx, "%d", id);
                epub_puts(ctx, "]</a></sup>");
            }
        } else {
            epub_puts(ctx, "[^");
            yamd_export_xml_escape(epub_body(ctx), label, strlen(label), 0);
            epub_puts(ctx, "]");
        }
        break;
    }
    case YAMD_MD_LINK: {
        const char *url = child->url ? child->url : "";
        if (url[0] && yamd_export_url_safe(url)) {
            epub_puts(ctx, "<a href=\"");
            yamd_export_xml_escape(epub_body(ctx), url, strlen(url), 1);
            epub_puts(ctx, "\">");
            epub_inline_children(ctx, child);
            epub_puts(ctx, "</a>");
        } else {
            epub_inline_children(ctx, child);
        }
        break;
    }
    case YAMD_MD_IMAGE: {
        const char *url = child->url ? child->url : "";
        yamd_md_buf alt;
        yamd_md_buf_init(&alt);
        yamd_export_plain_text(child, &alt);
        if (url[0] && yamd_export_url_safe(url)) {
            const char *src = url;
            const epub_img_item *embedded = epub_embed_image(ctx, url);
            if (embedded) src = embedded->path;
            ctx->image_count++;
            epub_puts(ctx, "<img src=\"");
            yamd_export_xml_escape(epub_body(ctx), src, strlen(src), 1);
            epub_puts(ctx, "\" alt=\"");
            yamd_export_xml_escape(epub_body(ctx), alt.data ? alt.data : "", alt.len, 1);
            epub_puts(ctx, "\"/>");
        } else {
            epub_puts(ctx, "[Image");
            if (alt.len) {
                epub_puts(ctx, ": ");
                yamd_export_xml_escape(epub_body(ctx), alt.data ? alt.data : "", alt.len, 0);
            }
            epub_puts(ctx, "]");
        }
        yamd_md_buf_free(&alt);
        break;
    }
    default:
        epub_inline_children(ctx, child);
        break;
    }
}

static void epub_inline_children(epub_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    if (!node) return;
    for (child = node->first_child; child; child = child->next)
        epub_inline_child(ctx, child);
}

static void epub_inlines(epub_ctx *ctx, const yamd_md_node *node) {
    epub_inline_children(ctx, node);
}

static void epub_finish_chapter(epub_ctx *ctx) {
    int ci = ctx->current;
    int i, any = 0;
    if (ci < 0 || ci >= ctx->chapter_count) return;
    if (ctx->chapters[ci].finished) return;
    ctx->chapters[ci].finished = 1;
    for (i = 0; i < ctx->fn_count; i++) {
        const yamd_md_node *def;
        if (ctx->fns[i].chapter != ci) continue;
        if (!any) {
            epub_puts(ctx, "<section class=\"footnotes\">\n");
            any = 1;
        }
        epub_puts(ctx, "<aside id=\"fn");
        epub_printf(ctx, "%d", ctx->fns[i].number);
        epub_puts(ctx, "\" epub:type=\"footnote\"><p><a href=\"#fnref");
        epub_printf(ctx, "%d", ctx->fns[i].number);
        epub_puts(ctx, "\">[");
        epub_printf(ctx, "%d", ctx->fns[i].number);
        epub_puts(ctx, "]</a> ");
        def = ctx->fns[i].def;
        if (def) epub_inlines(ctx, def);
        epub_puts(ctx, "</p></aside>\n");
    }
    if (any) epub_puts(ctx, "</section>\n");
}

static void epub_code_block(epub_ctx *ctx, const char *lit, size_t len, const char *klass,
                            int code_tag) {
    epub_puts(ctx, "<pre");
    if (klass && klass[0]) {
        epub_puts(ctx, " class=\"");
        epub_puts(ctx, klass);
        epub_puts(ctx, "\"");
    }
    epub_puts(ctx, ">");
    if (code_tag) epub_puts(ctx, "<code>");
    yamd_export_xml_escape(epub_body(ctx), lit ? lit : "", len, 0);
    if (code_tag) epub_puts(ctx, "</code>");
    epub_puts(ctx, "</pre>\n");
}

static void epub_block(epub_ctx *ctx, const yamd_md_node *node) {
    switch (node->type) {
    case YAMD_MD_PARAGRAPH:
        epub_puts(ctx, "<p>");
        epub_inlines(ctx, node);
        epub_puts(ctx, "</p>\n");
        break;
    case YAMD_MD_HEADING: {
        int level = node->level < 1 ? 1 : node->level > 6 ? 6 : node->level;
        yamd_md_buf title;
        int id;
        char tag[8];
        if (level == 1 && epub_body(ctx)->len > 0) {
            epub_finish_chapter(ctx);
            if (!epub_start_chapter(ctx)) break;
        }
        yamd_md_buf_init(&title);
        yamd_export_plain_text(node, &title);
        id = epub_add_heading(ctx, level, title.data ? title.data : "", title.len);
        if (level == 1 && ctx->chapters[ctx->current].title == NULL)
            ctx->chapters[ctx->current].title = epub_strdup(title.data ? title.data : "",
                                                            title.len);
        yamd_md_buf_free(&title);
        snprintf(tag, sizeof tag, "h%d", level);
        epub_puts(ctx, "<");
        epub_puts(ctx, tag);
        epub_puts(ctx, " id=\"sec-");
        epub_printf(ctx, "%d", id);
        epub_puts(ctx, "\">");
        epub_inlines(ctx, node);
        epub_puts(ctx, "</");
        epub_puts(ctx, tag);
        epub_puts(ctx, ">\n");
        break;
    }
    case YAMD_MD_THEMATIC_BREAK:
        epub_puts(ctx, "<hr/>\n");
        break;
    case YAMD_MD_CODE_BLOCK: {
        const char *info = node->info ? node->info : "";
        size_t info_len = node->info ? node->info_len : 0, i;
        char lang[64];
        size_t lang_len = 0;
        while (info_len && (*info == ' ' || *info == '\t')) {
            info++;
            info_len--;
        }
        for (i = 0; i < info_len && info[i] != ' ' && info[i] != '\t'; i++) {
            if (lang_len + 1 < sizeof lang) lang[lang_len++] = info[i];
        }
        lang[lang_len] = '\0';
        if (lang_len) {
            char klass[96];
            snprintf(klass, sizeof klass, "language-%s", lang);
            epub_code_block(ctx, node->literal ? node->literal : "",
                            node->literal ? node->literal_len : 0, klass, 1);
        } else {
            epub_code_block(ctx, node->literal ? node->literal : "",
                            node->literal ? node->literal_len : 0, NULL, 1);
        }
        break;
    }
    case YAMD_MD_HTML_BLOCK:
        epub_code_block(ctx, node->literal ? node->literal : "",
                        node->literal ? node->literal_len : 0, "html", 0);
        break;
    case YAMD_MD_FRONT_MATTER:
    case YAMD_MD_FOOTNOTE_DEF:
        break;
    case YAMD_MD_TOC:
        /* The navigation document (nav.xhtml) is the ePub table of contents;
         * an in-body [TOC] marker is not duplicated. */
        break;
    case YAMD_MD_MATH_BLOCK: {
        const char *s = node->literal ? node->literal : "";
        size_t len = node->literal ? node->literal_len : 0;
        while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) len--;
        epub_puts(ctx, "<div class=\"math\">");
        yamd_export_xml_escape(epub_body(ctx), s, len, 0);
        epub_puts(ctx, "</div>\n");
        break;
    }
    case YAMD_MD_DIAGRAM_BLOCK:
        epub_code_block(ctx, node->literal ? node->literal : "",
                        node->literal ? node->literal_len : 0, "mermaid", 0);
        break;
    case YAMD_MD_TABLE: {
        const yamd_md_node *row, *cell;
        int in_head = 0, in_body = 0;
        for (row = node->first_child; row; row = row->next) {
            if (row->type != YAMD_MD_TABLE_ROW) continue;
            if (row->header && !in_head) {
                if (in_body) {
                    epub_puts(ctx, "</tbody>\n");
                    in_body = 0;
                }
                epub_puts(ctx, "<table>\n<thead>\n");
                in_head = 1;
            } else if (!row->header && !in_body) {
                if (in_head) {
                    epub_puts(ctx, "</thead>\n");
                    in_head = 0;
                }
                epub_puts(ctx, "<tbody>\n");
                in_body = 1;
            }
            epub_puts(ctx, "<tr>");
            for (cell = row->first_child; cell; cell = cell->next) {
                const char *tag = row->header ? "th" : "td";
                epub_puts(ctx, "<");
                epub_puts(ctx, tag);
                if (cell->align == 2)
                    epub_puts(ctx, " style=\"text-align:center\"");
                else if (cell->align == 3)
                    epub_puts(ctx, " style=\"text-align:right\"");
                epub_puts(ctx, ">");
                epub_inlines(ctx, cell);
                epub_puts(ctx, "</");
                epub_puts(ctx, tag);
                epub_puts(ctx, ">");
            }
            epub_puts(ctx, "</tr>\n");
        }
        if (in_head) epub_puts(ctx, "</thead>\n");
        if (in_body) epub_puts(ctx, "</tbody>\n");
        if (!in_head && !in_body) epub_puts(ctx, "<table>\n");
        epub_puts(ctx, "</table>\n");
        break;
    }
    case YAMD_MD_BLOCK_QUOTE:
        if (node->admonition) {
            static const char *const k_titles[] = { "Note", "Tip", "Important", "Warning",
                                                    "Caution" };
            static const char *const k_classes[] = { "note", "tip", "important", "warning",
                                                     "caution" };
            int kind = node->admonition >= 1 && node->admonition <= 5 ? node->admonition : 1;
            epub_puts(ctx, "<aside class=\"admonition ");
            epub_puts(ctx, k_classes[kind - 1]);
            epub_puts(ctx, "\">\n<p><strong>");
            epub_puts(ctx, k_titles[kind - 1]);
            epub_puts(ctx, ":</strong></p>\n");
            epub_blocks(ctx, node);
            epub_puts(ctx, "</aside>\n");
        } else {
            epub_puts(ctx, "<blockquote>\n");
            epub_blocks(ctx, node);
            epub_puts(ctx, "</blockquote>\n");
        }
        break;
    case YAMD_MD_LIST: {
        const yamd_md_node *item;
        int ordered = node->ordered ? 1 : 0;
        if (ordered) {
            if (node->list_start > 0 && node->list_start != 1) {
                epub_puts(ctx, "<ol start=\"");
                epub_printf(ctx, "%d", node->list_start);
                epub_puts(ctx, "\">\n");
            } else {
                epub_puts(ctx, "<ol>\n");
            }
        } else {
            epub_puts(ctx, "<ul>\n");
        }
        for (item = node->first_child; item; item = item->next) {
            const yamd_md_node *sub;
            int first = 1;
            if (item->type != YAMD_MD_ITEM) continue;
            epub_puts(ctx, "<li>");
            if (item->task) epub_puts(ctx, item->task == 2 ? "[x] " : "[ ] ");
            for (sub = item->first_child; sub; sub = sub->next) {
                if (sub->type == YAMD_MD_PARAGRAPH) {
                    if (!first) epub_puts(ctx, "<p>");
                    epub_inlines(ctx, sub);
                    if (!first) epub_puts(ctx, "</p>");
                    first = 0;
                } else if (sub->type == YAMD_MD_LIST) {
                    epub_puts(ctx, "\n");
                    epub_block(ctx, sub);
                } else {
                    epub_puts(ctx, "\n");
                    epub_block(ctx, sub);
                }
            }
            epub_puts(ctx, "</li>\n");
        }
        epub_puts(ctx, ordered ? "</ol>\n" : "</ul>\n");
        break;
    }
    case YAMD_MD_ITEM:
        epub_blocks(ctx, node);
        break;
    default:
        break;
    }
}

static const char k_epub_container[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">\n"
    "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" "
    "media-type=\"application/oebps-package+xml\"/></rootfiles>\n"
    "</container>\n";

static const char k_epub_css[] =
    "body { font-family: Georgia, serif; line-height: 1.5; margin: 5%; }\n"
    "pre { background: #f5f5f5; padding: 0.5em; overflow-x: auto; }\n"
    "code { font-family: monospace; }\n"
    "table { border-collapse: collapse; }\n"
    "th, td { border: 1px solid #999; padding: 0.25em 0.5em; }\n"
    "blockquote, aside.admonition { border-left: 3px solid #ccc; padding-left: 1em; "
    "margin-left: 0; }\n"
    ".footnotes { border-top: 1px solid #ccc; margin-top: 2em; }\n";

static void epub_append_escaped(yamd_md_buf *out, const char *s, size_t len, int attr) {
    yamd_export_xml_escape(out, s ? s : "", s ? len : 0, attr);
}

static void epub_build_opf(epub_ctx *ctx, yamd_md_buf *out) {
    int i;
    yamd_md_buf_init(out);
    (void)yamd_md_buf_puts(
        out,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" "
        "unique-identifier=\"pub-id\" xml:lang=\"en\">\n"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n"
        "<dc:identifier id=\"pub-id\">urn:yamd:document</dc:identifier>\n"
        "<dc:title>");
    epub_append_escaped(out, ctx->book_title, strlen(ctx->book_title), 0);
    (void)yamd_md_buf_puts(
        out,
        "</dc:title>\n<dc:language>en</dc:language>\n<dc:creator>YaMD</dc:creator>\n"
        "<meta property=\"dcterms:modified\">2025-01-01T00:00:00Z</meta>\n"
        "</metadata>\n<manifest>\n"
        "<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" "
        "properties=\"nav\"/>\n"
        "<item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/>\n"
        "<item id=\"style\" href=\"style.css\" media-type=\"text/css\"/>\n");
    for (i = 0; i < ctx->chapter_count; i++) {
        char buf[160];
        snprintf(buf, sizeof buf,
                 "<item id=\"chapter%d\" href=\"chapter%d.xhtml\" "
                 "media-type=\"application/xhtml+xml\"/>\n",
                 i + 1, i + 1);
        (void)yamd_md_buf_puts(out, buf);
    }
    for (i = 0; i < ctx->media_count; i++) {
        char buf[256];
        snprintf(buf, sizeof buf,
                 "<item id=\"img%d\" href=\"%s\" media-type=\"%s\"/>\n",
                 i + 1, ctx->media[i].path, ctx->media[i].mime);
        (void)yamd_md_buf_puts(out, buf);
    }
    (void)yamd_md_buf_puts(out, "</manifest>\n<spine toc=\"ncx\">\n");
    for (i = 0; i < ctx->chapter_count; i++) {
        char buf[80];
        snprintf(buf, sizeof buf, "<itemref idref=\"chapter%d\"/>\n", i + 1);
        (void)yamd_md_buf_puts(out, buf);
    }
    (void)yamd_md_buf_puts(out, "</spine>\n</package>\n");
}

static void epub_build_nav(epub_ctx *ctx, yamd_md_buf *out) {
    int i;
    yamd_md_buf_init(out);
    (void)yamd_md_buf_puts(
        out,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE html>\n"
        "<html xmlns=\"http://www.w3.org/1999/xhtml\" "
        "xmlns:epub=\"http://www.idpf.org/2007/ops\" xml:lang=\"en\" lang=\"en\">\n"
        "<head><meta charset=\"utf-8\"/><title>Contents</title>"
        "<link rel=\"stylesheet\" type=\"text/css\" href=\"style.css\"/></head>\n<body>\n"
        "<nav epub:type=\"toc\" id=\"toc\">\n<h1>Table of Contents</h1>\n<ol>\n");
    if (ctx->heading_count == 0) {
        (void)yamd_md_buf_puts(out, "<li><a href=\"chapter1.xhtml\">");
        epub_append_escaped(out, ctx->book_title, strlen(ctx->book_title), 0);
        (void)yamd_md_buf_puts(out, "</a></li>\n");
    }
    for (i = 0; i < ctx->heading_count; i++) {
        const epub_heading *h = &ctx->headings[i];
        char buf[160];
        snprintf(buf, sizeof buf, "<li class=\"toc-level-%d\"><a href=\"chapter%d.xhtml#sec-%d\">",
                 h->level, h->chapter + 1, h->id);
        (void)yamd_md_buf_puts(out, buf);
        epub_append_escaped(out, h->title ? h->title : "", h->title ? strlen(h->title) : 0, 0);
        (void)yamd_md_buf_puts(out, "</a></li>\n");
    }
    (void)yamd_md_buf_puts(out, "</ol>\n</nav>\n</body>\n</html>\n");
}

static void epub_build_ncx(epub_ctx *ctx, yamd_md_buf *out) {
    int i;
    yamd_md_buf_init(out);
    (void)yamd_md_buf_puts(
        out,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">\n"
        "<head><meta name=\"dtb:uid\" content=\"urn:yamd:document\"/>"
        "<meta name=\"dtb:depth\" content=\"1\"/>"
        "<meta name=\"dtb:totalPageCount\" content=\"0\"/>"
        "<meta name=\"dtb:maxPageNumber\" content=\"0\"/></head>\n<docTitle><text>");
    epub_append_escaped(out, ctx->book_title, strlen(ctx->book_title), 0);
    (void)yamd_md_buf_puts(out, "</text></docTitle>\n<navMap>\n");
    for (i = 0; i < ctx->heading_count; i++) {
        const epub_heading *h = &ctx->headings[i];
        char buf[160];
        snprintf(buf, sizeof buf,
                 "<navPoint id=\"navPoint-%d\" playOrder=\"%d\"><navLabel><text>", h->id,
                 h->id);
        (void)yamd_md_buf_puts(out, buf);
        epub_append_escaped(out, h->title ? h->title : "", h->title ? strlen(h->title) : 0, 0);
        snprintf(buf, sizeof buf, "</text></navLabel><content src=\"chapter%d.xhtml#sec-%d\"/>"
                                   "</navPoint>\n",
                 h->chapter + 1, h->id);
        (void)yamd_md_buf_puts(out, buf);
    }
    (void)yamd_md_buf_puts(out, "</navMap>\n</ncx>\n");
}

static void epub_build_chapter_xhtml(epub_ctx *ctx, int index, yamd_md_buf *out) {
    const epub_chapter *ch = &ctx->chapters[index];
    yamd_md_buf_init(out);
    (void)yamd_md_buf_puts(
        out,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE html>\n"
        "<html xmlns=\"http://www.w3.org/1999/xhtml\" "
        "xmlns:epub=\"http://www.idpf.org/2007/ops\" xml:lang=\"en\" lang=\"en\">\n"
        "<head><meta charset=\"utf-8\"/><title>");
    if (ch->title)
        epub_append_escaped(out, ch->title, strlen(ch->title), 0);
    else if (ctx->chapter_count == 1)
        epub_append_escaped(out, ctx->book_title, strlen(ctx->book_title), 0);
    else {
        char buf[32];
        snprintf(buf, sizeof buf, "Chapter %d", index + 1);
        (void)yamd_md_buf_puts(out, buf);
    }
    (void)yamd_md_buf_puts(
        out,
        "</title><link rel=\"stylesheet\" type=\"text/css\" href=\"style.css\"/></head>\n"
        "<body>\n");
    if (ch->body.data && ch->body.len)
        (void)yamd_md_buf_append(out, ch->body.data, ch->body.len);
    (void)yamd_md_buf_puts(out, "</body>\n</html>\n");
}

static int epub_export_internal(const char *markdown, size_t len, int strict,
                                const char *base_dir, unsigned char **out,
                                size_t *out_len, char *err, size_t err_cap) {
    yamd_md_options mopts;
    yamd_md_document *doc = NULL;
    epub_ctx ctx;
    yamd_md_buf opf, nav, ncx, xhtml;
    yamd_zip *zip = NULL;
    const yamd_md_node *first;
    int i, ok = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len) {
        epub_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!markdown && len) {
        epub_error(err, err_cap, "invalid markdown");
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
        epub_error(err, err_cap, "cannot parse markdown");
        return 0;
    }
    yamd_md_settle(doc);
    memset(&ctx, 0, sizeof ctx);
    ctx.base_dir = base_dir;
    ctx.root = yamd_md_root_const(doc);
    yamd_md_buf_init(&opf);
    yamd_md_buf_init(&nav);
    yamd_md_buf_init(&ncx);
    yamd_md_buf_init(&xhtml);
    first = epub_first_heading(ctx.root);
    {
        yamd_md_buf title;
        yamd_md_buf_init(&title);
        if (first) yamd_export_plain_text(first, &title);
        if (title.len == 0) (void)yamd_md_buf_puts(&title, "Document");
        ctx.book_title = epub_strdup(title.data ? title.data : "Document", title.len);
        yamd_md_buf_free(&title);
    }
    if (!ctx.book_title || !epub_start_chapter(&ctx)) {
        epub_error(err, err_cap, "out of memory");
        goto cleanup;
    }
    if (ctx.root) epub_blocks(&ctx, ctx.root);
    epub_finish_chapter(&ctx);

    epub_build_opf(&ctx, &opf);
    epub_build_nav(&ctx, &nav);
    epub_build_ncx(&ctx, &ncx);

    zip = yamd_zip_create();
    if (!zip) {
        epub_error(err, err_cap, "out of memory");
        goto cleanup;
    }
    ok = yamd_zip_add(zip, "mimetype", "application/epub+zip", 20) &&
         yamd_zip_add(zip, "META-INF/container.xml", k_epub_container,
                      sizeof k_epub_container - 1) &&
         yamd_zip_add(zip, "OEBPS/content.opf", opf.data ? opf.data : "", opf.len) &&
         yamd_zip_add(zip, "OEBPS/nav.xhtml", nav.data ? nav.data : "", nav.len) &&
         yamd_zip_add(zip, "OEBPS/toc.ncx", ncx.data ? ncx.data : "", ncx.len) &&
         yamd_zip_add(zip, "OEBPS/style.css", k_epub_css, sizeof k_epub_css - 1);
    for (i = 0; ok && i < ctx.chapter_count; i++) {
        char name[64];
        epub_build_chapter_xhtml(&ctx, i, &xhtml);
        snprintf(name, sizeof name, "OEBPS/chapter%d.xhtml", i + 1);
        ok = yamd_zip_add(zip, name, xhtml.data ? xhtml.data : "", xhtml.len);
        yamd_md_buf_free(&xhtml);
        yamd_md_buf_init(&xhtml);
    }
    for (i = 0; ok && i < ctx.media_count; i++) {
        char zname[128];
        snprintf(zname, sizeof zname, "OEBPS/%s", ctx.media[i].path);
        ok = yamd_zip_add(zip, zname, (const char *)ctx.media[i].data, ctx.media[i].size);
    }
    if (ok) ok = yamd_zip_finish(zip, out, out_len);
    if (!ok) {
        epub_error(err, err_cap, "cannot create package");
        if (out) *out = NULL;
        if (out_len) *out_len = 0;
    }

cleanup:
    yamd_zip_free(zip);
    yamd_md_buf_free(&xhtml);
    yamd_md_buf_free(&ncx);
    yamd_md_buf_free(&nav);
    yamd_md_buf_free(&opf);
    for (i = 0; i < ctx.chapter_count; i++) {
        yamd_md_buf_free(&ctx.chapters[i].body);
        free(ctx.chapters[i].title);
    }
    free(ctx.chapters);
    for (i = 0; i < ctx.media_count; i++) {
        free(ctx.media[i].url);
        free(ctx.media[i].data);
    }
    free(ctx.media);
    for (i = 0; i < ctx.heading_count; i++) free(ctx.headings[i].title);
    free(ctx.headings);
    free(ctx.fns);
    free(ctx.book_title);
    yamd_md_free(doc);
    return ok;
}

int yamd_export_epub_file(const char *markdown, size_t len, int strict, const char *path,
                          char *err, size_t err_cap) {
    unsigned char *bytes = NULL;
    size_t bytes_len = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        epub_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_epub(markdown, len, strict, &bytes, &bytes_len, err, err_cap)) return 0;
    ok = yamd_export_write_file((const char *)bytes, bytes_len, path, NULL, NULL, err, err_cap);
    free(bytes);
    return ok;
}

int yamd_export_epub(const char *markdown, size_t len, int strict, unsigned char **out,
                     size_t *out_len, char *err, size_t err_cap) {
    return epub_export_internal(markdown, len, strict, NULL, out, out_len, err, err_cap);
}

int yamd_export_epub_in_dir(const char *markdown, size_t len, int strict,
                            const char *base_dir, unsigned char **out,
                            size_t *out_len, char *err, size_t err_cap) {
    return epub_export_internal(markdown, len, strict, base_dir, out, out_len, err, err_cap);
}

int yamd_export_epub_in_dir_file(const char *markdown, size_t len, int strict,
                                 const char *base_dir, const char *path,
                                 char *err, size_t err_cap) {
    unsigned char *bytes = NULL;
    size_t bytes_len = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        epub_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_epub_in_dir(markdown, len, strict, base_dir, &bytes, &bytes_len, err,
                                 err_cap))
        return 0;
    ok = yamd_export_write_file((const char *)bytes, bytes_len, path, NULL, NULL, err, err_cap);
    free(bytes);
    return ok;
}
