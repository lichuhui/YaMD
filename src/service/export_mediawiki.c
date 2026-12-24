#include "service/export_mediawiki.h"
#include "service/i18n.h"

#include "core/md.h"
#include "service/io.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct mw_ctx {
    const yamd_md_node *root;
    char list_prefix[16];
    size_t list_len;
    yamd_md_buf out;
} mw_ctx;

static void mw_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static void mw_puts(mw_ctx *ctx, const char *s) {
    (void)yamd_md_buf_puts(&ctx->out, s);
}

static void mw_putc(mw_ctx *ctx, char c) {
    (void)yamd_md_buf_append(&ctx->out, &c, 1);
}

static void mw_put_int(mw_ctx *ctx, int value) {
    char buf[32];
    snprintf(buf, sizeof buf, "%d", value);
    mw_puts(ctx, buf);
}

static void mw_escape(mw_ctx *ctx, const char *s, size_t len) {
    size_t i;
    if (!s) return;
    for (i = 0; i < len; i++) {
        const char *rep = NULL;
        switch (s[i]) {
        case '&': rep = "&amp;"; break;
        case '<': rep = "&lt;"; break;
        case '>': rep = "&gt;"; break;
        default: break;
        }
        if (rep) {
            mw_puts(ctx, rep);
        } else {
            (void)yamd_md_buf_append(&ctx->out, s + i, 1);
        }
    }
}

static const yamd_md_node *mw_find_footnote(const yamd_md_node *node, const char *label) {
    const yamd_md_node *child;
    if (!node || !label) return NULL;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_FOOTNOTE_DEF && child->label &&
            strcmp(child->label, label) == 0)
            return child;
        {
            const yamd_md_node *hit = mw_find_footnote(child, label);
            if (hit) return hit;
        }
    }
    return NULL;
}

static void mw_inlines(mw_ctx *ctx, const yamd_md_node *node);

static void mw_inline_children(mw_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    if (!node) return;
    for (child = node->first_child; child; child = child->next) {
        const char *lit = child->literal ? child->literal : "";
        size_t lit_len = child->literal ? child->literal_len : 0;
        switch (child->type) {
        case YAMD_MD_TEXT:
            mw_escape(ctx, lit, lit_len);
            break;
        case YAMD_MD_SOFTBREAK:
            mw_putc(ctx, '\n');
            break;
        case YAMD_MD_LINEBREAK:
            mw_puts(ctx, "<br />\n");
            break;
        case YAMD_MD_CODE:
            mw_puts(ctx, "<code>");
            mw_escape(ctx, lit, lit_len);
            mw_puts(ctx, "</code>");
            break;
        case YAMD_MD_HTML_INLINE:
            mw_escape(ctx, lit, lit_len);
            break;
        case YAMD_MD_EMPH:
            mw_puts(ctx, "''");
            mw_inlines(ctx, child);
            mw_puts(ctx, "''");
            break;
        case YAMD_MD_STRONG:
            mw_puts(ctx, "'''");
            mw_inlines(ctx, child);
            mw_puts(ctx, "'''");
            break;
        case YAMD_MD_DEL:
            mw_puts(ctx, "<s>");
            mw_inlines(ctx, child);
            mw_puts(ctx, "</s>");
            break;
        case YAMD_MD_HIGHLIGHT:
            mw_puts(ctx, "<mark>");
            mw_inlines(ctx, child);
            mw_puts(ctx, "</mark>");
            break;
        case YAMD_MD_SUB:
            mw_puts(ctx, "<sub>");
            mw_escape(ctx, lit, lit_len);
            mw_puts(ctx, "</sub>");
            break;
        case YAMD_MD_SUP:
            mw_puts(ctx, "<sup>");
            mw_escape(ctx, lit, lit_len);
            mw_puts(ctx, "</sup>");
            break;
        case YAMD_MD_MATH_INLINE:
            mw_puts(ctx, "<math>");
            (void)yamd_md_buf_append(&ctx->out, lit, lit_len);
            mw_puts(ctx, "</math>");
            break;
        case YAMD_MD_FOOTNOTE_REF: {
            const char *label = child->label ? child->label : "";
            const yamd_md_node *def = mw_find_footnote(ctx->root, label);
            if (def) {
                mw_puts(ctx, "<ref>");
                mw_inlines(ctx, def);
                mw_puts(ctx, "</ref>");
            } else {
                mw_puts(ctx, "[^");
                mw_escape(ctx, label, strlen(label));
                mw_putc(ctx, ']');
            }
            break;
        }
        case YAMD_MD_LINK: {
            const char *url = child->url ? child->url : "";
            if (url[0]) {
                mw_puts(ctx, "[");
                mw_escape(ctx, url, strlen(url));
                if (child->first_child) {
                    mw_putc(ctx, ' ');
                    mw_inlines(ctx, child);
                }
                mw_putc(ctx, ']');
            } else {
                mw_inlines(ctx, child);
            }
            break;
        }
        case YAMD_MD_IMAGE: {
            const char *url = child->url ? child->url : "";
            if (url[0]) {
                mw_puts(ctx, "[[File:");
                mw_escape(ctx, url, strlen(url));
                mw_putc(ctx, '|');
                mw_inlines(ctx, child);
                mw_puts(ctx, "]]");
            } else {
                mw_inlines(ctx, child);
            }
            break;
        }
        default:
            mw_inlines(ctx, child);
            break;
        }
    }
}

static void mw_inlines(mw_ctx *ctx, const yamd_md_node *node) {
    mw_inline_children(ctx, node);
}

static void mw_blocks(mw_ctx *ctx, const yamd_md_node *node);
static void mw_block(mw_ctx *ctx, const yamd_md_node *node);

static void mw_blocks(mw_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    for (child = node ? node->first_child : NULL; child; child = child->next)
        mw_block(ctx, child);
}

static void mw_item_html(mw_ctx *ctx, const yamd_md_node *item) {
    const yamd_md_node *child;
    mw_puts(ctx, "<li>");
    for (child = item->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_PARAGRAPH) {
            mw_inlines(ctx, child);
            if (child->next) mw_putc(ctx, '\n');
        } else {
            mw_block(ctx, child);
        }
    }
    mw_puts(ctx, "</li>\n");
}

static void mw_list(mw_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    if (node->ordered && node->list_start != 1) {
        mw_puts(ctx, "<ol start=\"");
        mw_put_int(ctx, node->list_start);
        mw_puts(ctx, "\">\n");
        for (child = node->first_child; child; child = child->next) {
            if (child->type == YAMD_MD_ITEM) mw_item_html(ctx, child);
        }
        mw_puts(ctx, "</ol>\n");
        if (ctx->list_len == 0) mw_puts(ctx, "\n");
        return;
    }
    if (ctx->list_len + 1 < sizeof ctx->list_prefix) {
        ctx->list_prefix[ctx->list_len++] = node->ordered ? '#' : '*';
        ctx->list_prefix[ctx->list_len] = '\0';
    }
    for (child = node->first_child; child; child = child->next) {
        const yamd_md_node *sub;
        if (child->type != YAMD_MD_ITEM) continue;
        mw_puts(ctx, ctx->list_prefix);
        if (child->task) mw_puts(ctx, child->task == 2 ? " [x] " : " [ ] ");
        else mw_putc(ctx, ' ');
        if (child->first_child && child->first_child->type == YAMD_MD_PARAGRAPH) {
            mw_inlines(ctx, child->first_child);
            mw_putc(ctx, '\n');
            sub = child->first_child->next;
        } else {
            mw_putc(ctx, '\n');
            sub = child->first_child;
        }
        for (; sub; sub = sub->next) mw_block(ctx, sub);
    }
    if (ctx->list_len > 0) ctx->list_len--;
    ctx->list_prefix[ctx->list_len] = '\0';
    /* Items already end with a newline. Add the list-block separator blank
     * line only after the outermost list; a blank line after a nested list
     * would terminate the enclosing list in MediaWiki's parser. */
    if (ctx->list_len == 0) mw_puts(ctx, "\n");
}

static void mw_table(mw_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *row, *cell;
    mw_puts(ctx, "{| class=\"wikitable\"\n");
    for (row = node->first_child; row; row = row->next) {
        if (row->type != YAMD_MD_TABLE_ROW) continue;
        mw_puts(ctx, "|-\n");
        for (cell = row->first_child; cell; cell = cell->next) {
            static const char *const k_align[] = { "", "left", "center", "right" };
            mw_puts(ctx, row->header ? "! " : "| ");
            if (cell->align >= 1 && cell->align <= 3) {
                mw_puts(ctx, "align=\"");
                mw_puts(ctx, k_align[cell->align]);
                mw_puts(ctx, "\" | ");
            }
            mw_inlines(ctx, cell);
            mw_putc(ctx, '\n');
        }
    }
    mw_puts(ctx, "|}\n\n");
}

static void mw_block(mw_ctx *ctx, const yamd_md_node *node) {
    switch (node->type) {
    case YAMD_MD_PARAGRAPH:
        mw_inlines(ctx, node);
        mw_puts(ctx, "\n\n");
        break;
    case YAMD_MD_HEADING: {
        int level = node->level < 1 ? 1 : node->level > 6 ? 6 : node->level;
        int i;
        for (i = 0; i < level; i++) mw_putc(ctx, '=');
        mw_putc(ctx, ' ');
        mw_inlines(ctx, node);
        mw_putc(ctx, ' ');
        for (i = 0; i < level; i++) mw_putc(ctx, '=');
        mw_puts(ctx, "\n\n");
        break;
    }
    case YAMD_MD_THEMATIC_BREAK:
        mw_puts(ctx, "----\n\n");
        break;
    case YAMD_MD_CODE_BLOCK: {
        const char *info = node->info ? node->info : "";
        size_t info_len = node->info ? node->info_len : 0, i;
        while (info_len && (*info == ' ' || *info == '\t')) {
            info++;
            info_len--;
        }
        for (i = 0; i < info_len; i++) {
            if (info[i] == ' ' || info[i] == '\t') {
                info_len = i;
                break;
            }
        }
        mw_puts(ctx, "<pre");
        if (info_len) {
            mw_puts(ctx, " class=\"language-");
            mw_escape(ctx, info, info_len);
            mw_putc(ctx, '"');
        }
        mw_putc(ctx, '>');
        mw_escape(ctx, node->literal ? node->literal : "",
                  node->literal ? node->literal_len : 0);
        mw_puts(ctx, "</pre>\n\n");
        break;
    }
    case YAMD_MD_HTML_BLOCK:
        mw_puts(ctx, "<pre>");
        mw_escape(ctx, node->literal ? node->literal : "",
                  node->literal ? node->literal_len : 0);
        mw_puts(ctx, "</pre>\n\n");
        break;
    case YAMD_MD_FRONT_MATTER:
    case YAMD_MD_FOOTNOTE_DEF:
        break;
    case YAMD_MD_TOC:
        mw_puts(ctx, "__TOC__\n\n");
        break;
    case YAMD_MD_MATH_BLOCK:
        mw_puts(ctx, "<math display=\"block\">");
        if (node->literal && node->literal_len)
            (void)yamd_md_buf_append(&ctx->out, node->literal, node->literal_len);
        mw_puts(ctx, "</math>\n\n");
        break;
    case YAMD_MD_DIAGRAM_BLOCK:
        mw_puts(ctx, "<pre class=\"mermaid\">");
        mw_escape(ctx, node->literal ? node->literal : "",
                  node->literal ? node->literal_len : 0);
        mw_puts(ctx, "</pre>\n\n");
        break;
    case YAMD_MD_TABLE:
        mw_table(ctx, node);
        break;
    case YAMD_MD_BLOCK_QUOTE:
        if (node->admonition) {
            static const char *const k_titles[] = { "Note", "Tip", "Important", "Warning",
                                                    "Caution" };
            int kind = node->admonition >= 1 && node->admonition <= 5 ? node->admonition : 1;
            mw_puts(ctx, "<blockquote>\n'''");
            mw_puts(ctx, k_titles[kind - 1]);
            mw_puts(ctx, ":'''\n");
            mw_blocks(ctx, node);
            mw_puts(ctx, "</blockquote>\n\n");
        } else {
            mw_puts(ctx, "<blockquote>\n");
            mw_blocks(ctx, node);
            mw_puts(ctx, "</blockquote>\n\n");
        }
        break;
    case YAMD_MD_LIST:
        mw_list(ctx, node);
        break;
    case YAMD_MD_ITEM:
        mw_item_html(ctx, node);
        break;
    default:
        break;
    }
}

int yamd_export_mediawiki(const char *markdown, size_t len, int strict, char **out,
                          size_t *out_len, char *err, size_t err_cap) {
    yamd_md_options mopts;
    yamd_md_document *doc = NULL;
    mw_ctx ctx;
    int ok = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len) {
        mw_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!markdown && len) {
        mw_error(err, err_cap, "invalid markdown");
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
        mw_error(err, err_cap, "cannot parse markdown");
        return 0;
    }
    yamd_md_settle(doc);
    memset(&ctx, 0, sizeof ctx);
    ctx.root = yamd_md_root_const(doc);
    yamd_md_buf_init(&ctx.out);
    if (ctx.root) mw_blocks(&ctx, ctx.root);
    if (!ctx.out.data) {
        mw_error(err, err_cap, "out of memory");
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

int yamd_export_mediawiki_file(const char *markdown, size_t len, int strict, const char *path,
                               char *err, size_t err_cap) {
    char *text = NULL;
    size_t text_len = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        mw_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_mediawiki(markdown, len, strict, &text, &text_len, err, err_cap))
        return 0;
    ok = yamd_export_write_file(text, text_len, path, NULL, NULL, err, err_cap);
    free(text);
    return ok;
}
