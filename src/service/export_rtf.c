#include "service/export_rtf.h"
#include "service/i18n.h"

#include "core/md.h"
#include "core/utf8.h"
#include "service/io.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct rtf_ctx {
    const yamd_md_node *root;
    int indent;
    int list_depth;
    int list_ordered[8];
    int list_index[8];
    yamd_md_buf out;
} rtf_ctx;

static void rtf_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static void rtf_puts(rtf_ctx *ctx, const char *s) {
    (void)yamd_md_buf_puts(&ctx->out, s);
}

static void rtf_putc(rtf_ctx *ctx, char c) {
    (void)yamd_md_buf_append(&ctx->out, &c, 1);
}

static void rtf_put_unicode_unit(rtf_ctx *ctx, unsigned unit) {
    char buf[32];
    int signedv = unit > 0x7FFFu ? (int)unit - 0x10000 : (int)unit;
    snprintf(buf, sizeof buf, "\\u%d?", signedv);
    rtf_puts(ctx, buf);
}

static void rtf_text(rtf_ctx *ctx, const char *s, size_t len) {
    size_t at = 0;
    if (!s) return;
    while (at < len) {
        uint32_t cp = 0;
        int n = yamd_utf8_decode(s, len, at, &cp);
        if (n <= 0) {
            cp = (unsigned char)s[at];
            n = 1;
        }
        if (cp == '\\') {
            rtf_puts(ctx, "\\\\");
        } else if (cp == '{') {
            rtf_puts(ctx, "\\{");
        } else if (cp == '}') {
            rtf_puts(ctx, "\\}");
        } else if (cp == '\n') {
            rtf_puts(ctx, "\\line ");
        } else if (cp == '\r') {
        } else if (cp == '\t') {
            rtf_puts(ctx, "\\tab ");
        } else if (cp < 0x20u) {
        } else if (cp < 0x80u) {
            rtf_putc(ctx, (char)cp);
        } else if (cp <= 0xFFFFu) {
            rtf_put_unicode_unit(ctx, (unsigned)cp);
        } else {
            uint32_t v = cp - 0x10000u;
            rtf_put_unicode_unit(ctx, 0xD800u + (v >> 10));
            rtf_put_unicode_unit(ctx, 0xDC00u + (v & 0x3FFu));
        }
        at += (size_t)n;
    }
}

static const yamd_md_node *rtf_find_footnote(const yamd_md_node *node, const char *label) {
    const yamd_md_node *child;
    if (!node || !label) return NULL;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_FOOTNOTE_DEF && child->label &&
            strcmp(child->label, label) == 0)
            return child;
        {
            const yamd_md_node *hit = rtf_find_footnote(child, label);
            if (hit) return hit;
        }
    }
    return NULL;
}

static void rtf_inlines(rtf_ctx *ctx, const yamd_md_node *node);
static void rtf_block(rtf_ctx *ctx, const yamd_md_node *node);

static void rtf_inline_children(rtf_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    if (!node) return;
    for (child = node->first_child; child; child = child->next) {
        const char *lit = child->literal ? child->literal : "";
        size_t lit_len = child->literal ? child->literal_len : 0;
        switch (child->type) {
        case YAMD_MD_TEXT:
            rtf_text(ctx, lit, lit_len);
            break;
        case YAMD_MD_SOFTBREAK:
            rtf_putc(ctx, ' ');
            break;
        case YAMD_MD_LINEBREAK:
            rtf_puts(ctx, "\\line ");
            break;
        case YAMD_MD_CODE:
            rtf_puts(ctx, "{\\f1 ");
            rtf_text(ctx, lit, lit_len);
            rtf_putc(ctx, '}');
            break;
        case YAMD_MD_HTML_INLINE:
            rtf_text(ctx, lit, lit_len);
            break;
        case YAMD_MD_EMPH:
            rtf_puts(ctx, "{\\i ");
            rtf_inlines(ctx, child);
            rtf_putc(ctx, '}');
            break;
        case YAMD_MD_STRONG:
            rtf_puts(ctx, "{\\b ");
            rtf_inlines(ctx, child);
            rtf_putc(ctx, '}');
            break;
        case YAMD_MD_DEL:
            rtf_puts(ctx, "{\\strike ");
            rtf_inlines(ctx, child);
            rtf_putc(ctx, '}');
            break;
        case YAMD_MD_HIGHLIGHT:
            rtf_puts(ctx, "{\\highlight2 ");
            rtf_inlines(ctx, child);
            rtf_putc(ctx, '}');
            break;
        case YAMD_MD_SUB:
            rtf_puts(ctx, "{\\sub ");
            rtf_text(ctx, lit, lit_len);
            rtf_putc(ctx, '}');
            break;
        case YAMD_MD_SUP:
            rtf_puts(ctx, "{\\super ");
            rtf_text(ctx, lit, lit_len);
            rtf_putc(ctx, '}');
            break;
        case YAMD_MD_MATH_INLINE:
            rtf_puts(ctx, "{\\f1 ");
            rtf_text(ctx, lit, lit_len);
            rtf_putc(ctx, '}');
            break;
        case YAMD_MD_FOOTNOTE_REF: {
            const char *label = child->label ? child->label : "";
            const yamd_md_node *def = rtf_find_footnote(ctx->root, label);
            if (def) {
                rtf_puts(ctx, "{\\footnote ");
                rtf_inlines(ctx, def);
                rtf_putc(ctx, '}');
            } else {
                rtf_puts(ctx, "[^");
                rtf_text(ctx, label, strlen(label));
                rtf_putc(ctx, ']');
            }
            break;
        }
        case YAMD_MD_LINK: {
            const char *url = child->url ? child->url : "";
            if (url[0]) {
                rtf_puts(ctx, "{\\field{\\*\\fldinst{HYPERLINK \"");
                rtf_text(ctx, url, strlen(url));
                rtf_puts(ctx, "\"}}{\\fldrslt ");
                rtf_inlines(ctx, child);
                rtf_puts(ctx, "}}");
            } else {
                rtf_inlines(ctx, child);
            }
            break;
        }
        case YAMD_MD_IMAGE: {
            const char *url = child->url ? child->url : "";
            if (url[0]) {
                rtf_puts(ctx, "{\\field{\\*\\fldinst{INCLUDEPICTURE \"");
                rtf_text(ctx, url, strlen(url));
                rtf_puts(ctx, "\"}}{\\fldrslt ");
                rtf_inlines(ctx, child);
                rtf_puts(ctx, "}}");
            } else {
                rtf_inlines(ctx, child);
            }
            break;
        }
        default:
            rtf_inlines(ctx, child);
            break;
        }
    }
}

static void rtf_inlines(rtf_ctx *ctx, const yamd_md_node *node) {
    rtf_inline_children(ctx, node);
}

static void rtf_blocks(rtf_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    for (child = node ? node->first_child : NULL; child; child = child->next)
        rtf_block(ctx, child);
}

static void rtf_preformatted(rtf_ctx *ctx, const char *s, size_t len, int half_points) {
    int n = half_points > 0 ? half_points : 20;
    char head[64];
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) len--;
    snprintf(head, sizeof head, "{\\pard\\f1\\fs%d ", n);
    rtf_puts(ctx, head);
    if (ctx->indent > 0) {
        char ind[32];
        snprintf(ind, sizeof ind, "\\li%d ", ctx->indent);
        rtf_puts(ctx, ind);
    }
    rtf_text(ctx, s ? s : "", len);
    rtf_puts(ctx, "\\par}\n");
}

static void rtf_table(rtf_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *row, *cell;
    int cols = 0, i;
    for (row = node->first_child; row; row = row->next) {
        int n = 0;
        if (row->type != YAMD_MD_TABLE_ROW) continue;
        for (cell = row->first_child; cell; cell = cell->next) n++;
        if (n > cols) cols = n;
    }
    if (cols <= 0) cols = 1;
    rtf_puts(ctx, "\\trowd");
    for (i = 1; i <= cols; i++) {
        char buf[32];
        snprintf(buf, sizeof buf, "\\cellx%d", i * 3000);
        rtf_puts(ctx, buf);
    }
    rtf_putc(ctx, '\n');
    for (row = node->first_child; row; row = row->next) {
        if (row->type != YAMD_MD_TABLE_ROW) continue;
        for (cell = row->first_child; cell; cell = cell->next) {
            rtf_puts(ctx, "\\pard\\intbl");
            if (cell->align == 2) rtf_puts(ctx, "\\qc ");
            else if (cell->align == 3) rtf_puts(ctx, "\\qr ");
            else rtf_puts(ctx, "\\ql ");
            if (row->header) rtf_puts(ctx, "{\\b ");
            rtf_inlines(ctx, cell);
            if (row->header) rtf_putc(ctx, '}');
            rtf_puts(ctx, "\\cell ");
        }
        rtf_puts(ctx, "\\row\n");
    }
    rtf_puts(ctx, "{\\pard\\f0\\fs22 \\par}\n");
}

static void rtf_list(rtf_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    int depth = ctx->list_depth;
    if (depth < 8) {
        ctx->list_ordered[depth] = node->ordered;
        ctx->list_index[depth] = node->list_start;
    }
    ctx->list_depth = depth + 1;
    for (child = node->first_child; child; child = child->next) {
        const yamd_md_node *sub;
        int ind, marker_depth;
        char head[96], marker[32];
        if (child->type != YAMD_MD_ITEM) continue;
        marker_depth = depth < 7 ? depth : 7;
        ind = ctx->indent + (depth + 1) * 360;
        if (node->ordered) {
            int number = ctx->list_index[marker_depth];
            ctx->list_index[marker_depth] = number + 1;
            snprintf(marker, sizeof marker, "%d.\\tab ", number);
        } else {
            snprintf(marker, sizeof marker, "\\bullet\\tab ");
        }
        snprintf(head, sizeof head, "{\\pard\\f0\\fs22\\li%d\\fi-180 ", ind);
        rtf_puts(ctx, head);
        rtf_puts(ctx, marker);
        if (child->task) rtf_puts(ctx, child->task == 2 ? "[x] " : "[ ] ");
        if (child->first_child && child->first_child->type == YAMD_MD_PARAGRAPH) {
            rtf_inlines(ctx, child->first_child);
            rtf_puts(ctx, "\\par}\n");
            sub = child->first_child->next;
        } else {
            rtf_puts(ctx, "\\par}\n");
            sub = child->first_child;
        }
        for (; sub; sub = sub->next) rtf_block(ctx, sub);
    }
    ctx->list_depth = depth;
}

static const char *rtf_admonition_title(int kind) {
    static const char *const k_titles[] = { "Note", "Tip", "Important", "Warning",
                                            "Caution" };
    if (kind < 1 || kind > 5) kind = 1;
    return k_titles[kind - 1];
}

static void rtf_block(rtf_ctx *ctx, const yamd_md_node *node) {
    switch (node->type) {
    case YAMD_MD_PARAGRAPH: {
        char head[64];
        snprintf(head, sizeof head, "{\\pard\\f0\\fs22");
        rtf_puts(ctx, head);
        if (ctx->indent > 0) {
            char ind[32];
            snprintf(ind, sizeof ind, "\\li%d", ctx->indent);
            rtf_puts(ctx, ind);
        }
        rtf_putc(ctx, ' ');
        rtf_inlines(ctx, node);
        rtf_puts(ctx, "\\par}\n");
        break;
    }
    case YAMD_MD_HEADING: {
        static const int k_sizes[] = { 40, 32, 28, 24, 22, 22 };
        int level = node->level < 1 ? 1 : node->level > 6 ? 6 : node->level;
        char head[64];
        snprintf(head, sizeof head, "{\\pard\\f0\\fs%d\\b ", k_sizes[level - 1]);
        rtf_puts(ctx, head);
        rtf_inlines(ctx, node);
        rtf_puts(ctx, "\\par}\n");
        break;
    }
    case YAMD_MD_THEMATIC_BREAK:
        rtf_puts(ctx, "{\\pard\\brdrb\\brdrs\\brdrw10 \\par}\n");
        break;
    case YAMD_MD_CODE_BLOCK:
        rtf_preformatted(ctx, node->literal ? node->literal : "",
                         node->literal ? node->literal_len : 0, 20);
        break;
    case YAMD_MD_HTML_BLOCK:
        rtf_preformatted(ctx, node->literal ? node->literal : "",
                         node->literal ? node->literal_len : 0, 20);
        break;
    case YAMD_MD_FRONT_MATTER:
    case YAMD_MD_FOOTNOTE_DEF:
        break;
    case YAMD_MD_TOC:
        rtf_puts(ctx,
                 "{\\field{\\*\\fldinst{TOC \\\\o \"1-3\"}}{\\fldrslt Table of Contents}}\\par\n");
        break;
    case YAMD_MD_MATH_BLOCK:
        rtf_preformatted(ctx, node->literal ? node->literal : "",
                         node->literal ? node->literal_len : 0, 22);
        break;
    case YAMD_MD_DIAGRAM_BLOCK:
        rtf_preformatted(ctx, node->literal ? node->literal : "",
                         node->literal ? node->literal_len : 0, 20);
        break;
    case YAMD_MD_TABLE:
        rtf_table(ctx, node);
        break;
    case YAMD_MD_BLOCK_QUOTE:
        if (node->admonition) {
            char head[80];
            ctx->indent += 720;
            snprintf(head, sizeof head, "{\\pard\\f0\\fs22\\li%d {\\b %s:}\\par}\n",
                     ctx->indent, rtf_admonition_title(node->admonition));
            rtf_puts(ctx, head);
            rtf_blocks(ctx, node);
            ctx->indent -= 720;
        } else {
            ctx->indent += 720;
            rtf_blocks(ctx, node);
            ctx->indent -= 720;
        }
        break;
    case YAMD_MD_LIST:
        rtf_list(ctx, node);
        break;
    case YAMD_MD_ITEM:
        rtf_blocks(ctx, node);
        break;
    default:
        break;
    }
}

int yamd_export_rtf(const char *markdown, size_t len, int strict, char **out,
                    size_t *out_len, char *err, size_t err_cap) {
    yamd_md_options mopts;
    yamd_md_document *doc = NULL;
    rtf_ctx ctx;
    int ok = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len) {
        rtf_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!markdown && len) {
        rtf_error(err, err_cap, "invalid markdown");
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
        rtf_error(err, err_cap, "cannot parse markdown");
        return 0;
    }
    yamd_md_settle(doc);
    memset(&ctx, 0, sizeof ctx);
    ctx.root = yamd_md_root_const(doc);
    yamd_md_buf_init(&ctx.out);
    rtf_puts(&ctx,
             "{\\rtf1\\ansi\\ansicpg1252\\deff0\n"
             "{\\fonttbl{\\f0\\fswiss Helvetica;}{\\f1\\fmodern Courier New;}}\n"
             "{\\colortbl;\\red0\\green0\\blue0;\\red255\\green255\\blue0;"
             "\\red128\\green128\\blue128;}\n"
             "\\viewkind4\\uc1\\pard\\f0\\fs22\n");
    if (ctx.root) rtf_blocks(&ctx, ctx.root);
    rtf_puts(&ctx, "}\n");
    if (!ctx.out.data) {
        rtf_error(err, err_cap, "out of memory");
    } else {
        *out = ctx.out.data;
        *out_len = ctx.out.len;
        ctx.out.data = NULL;
        ctx.out.len = 0;
        ctx.out.cap = 0;
        ok = 1;
    }
    yamd_md_buf_free(&ctx.out);
    yamd_md_free(doc);
    return ok;
}

int yamd_export_rtf_file(const char *markdown, size_t len, int strict, const char *path,
                         char *err, size_t err_cap) {
    char *text = NULL;
    size_t text_len = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        rtf_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_rtf(markdown, len, strict, &text, &text_len, err, err_cap)) return 0;
    ok = yamd_export_write_file(text, text_len, path, NULL, NULL, err, err_cap);
    free(text);
    return ok;
}
