#include "service/export_latex.h"
#include "service/i18n.h"

#include "core/md.h"
#include "service/io.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct latex_ctx {
    const yamd_md_node *root;
    int list_depth;
    yamd_md_buf out;
} latex_ctx;

static void latex_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static void latex_puts(latex_ctx *ctx, const char *s) {
    (void)yamd_md_buf_puts(&ctx->out, s);
}

static void latex_putc(latex_ctx *ctx, char c) {
    (void)yamd_md_buf_append(&ctx->out, &c, 1);
}

static void latex_put_int(latex_ctx *ctx, int value) {
    char buf[32];
    snprintf(buf, sizeof buf, "%d", value);
    latex_puts(ctx, buf);
}

static void latex_escape(latex_ctx *ctx, const char *s, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        const char *rep = NULL;
        switch (s[i]) {
        case '\\': rep = "\\textbackslash{}"; break;
        case '{': rep = "\\{"; break;
        case '}': rep = "\\}"; break;
        case '$': rep = "\\$"; break;
        case '&': rep = "\\&"; break;
        case '#': rep = "\\#"; break;
        case '^': rep = "\\textasciicircum{}"; break;
        case '_': rep = "\\_"; break;
        case '%': rep = "\\%"; break;
        case '~': rep = "\\textasciitilde{}"; break;
        default: break;
        }
        if (rep) {
            latex_puts(ctx, rep);
        } else {
            (void)yamd_md_buf_append(&ctx->out, s + i, 1);
        }
    }
}

static void latex_inlines(latex_ctx *ctx, const yamd_md_node *node);

static const yamd_md_node *latex_find_footnote(const yamd_md_node *node, const char *label) {
    const yamd_md_node *child;
    if (!node || !label) return NULL;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_FOOTNOTE_DEF && child->label &&
            strcmp(child->label, label) == 0)
            return child;
        {
            const yamd_md_node *hit = latex_find_footnote(child, label);
            if (hit) return hit;
        }
    }
    return NULL;
}

static void latex_inline_child(latex_ctx *ctx, const yamd_md_node *child) {
    const char *lit = child->literal ? child->literal : "";
    size_t lit_len = child->literal ? child->literal_len : 0;
    switch (child->type) {
    case YAMD_MD_TEXT:
        latex_escape(ctx, lit, lit_len);
        break;
    case YAMD_MD_SOFTBREAK:
        latex_putc(ctx, '\n');
        break;
    case YAMD_MD_LINEBREAK:
        latex_puts(ctx, "\\\\\n");
        break;
    case YAMD_MD_CODE:
        latex_puts(ctx, "\\texttt{");
        latex_escape(ctx, lit, lit_len);
        latex_putc(ctx, '}');
        break;
    case YAMD_MD_HTML_INLINE:
        latex_escape(ctx, lit, lit_len);
        break;
    case YAMD_MD_EMPH:
        latex_puts(ctx, "\\emph{");
        latex_inlines(ctx, child);
        latex_putc(ctx, '}');
        break;
    case YAMD_MD_STRONG:
        latex_puts(ctx, "\\textbf{");
        latex_inlines(ctx, child);
        latex_putc(ctx, '}');
        break;
    case YAMD_MD_DEL:
        latex_puts(ctx, "\\sout{");
        latex_inlines(ctx, child);
        latex_putc(ctx, '}');
        break;
    case YAMD_MD_HIGHLIGHT:
        latex_puts(ctx, "\\hl{");
        latex_inlines(ctx, child);
        latex_putc(ctx, '}');
        break;
    case YAMD_MD_SUB:
        latex_puts(ctx, "\\textsubscript{");
        latex_escape(ctx, lit, lit_len);
        latex_putc(ctx, '}');
        break;
    case YAMD_MD_SUP:
        latex_puts(ctx, "\\textsuperscript{");
        latex_escape(ctx, lit, lit_len);
        latex_putc(ctx, '}');
        break;
    case YAMD_MD_MATH_INLINE:
        latex_putc(ctx, '$');
        (void)yamd_md_buf_append(&ctx->out, lit, lit_len);
        latex_putc(ctx, '$');
        break;
    case YAMD_MD_FOOTNOTE_REF: {
        const char *label = child->label ? child->label : "";
        const yamd_md_node *def = latex_find_footnote(ctx->root, label);
        if (def) {
            latex_puts(ctx, "\\footnote{");
            latex_inlines(ctx, def);
            latex_putc(ctx, '}');
        } else {
            latex_puts(ctx, "[^");
            latex_escape(ctx, label, strlen(label));
            latex_putc(ctx, ']');
        }
        break;
    }
    case YAMD_MD_LINK: {
        const char *url = child->url ? child->url : "";
        if (url[0]) {
            latex_puts(ctx, "\\href{");
            latex_escape(ctx, url, strlen(url));
            latex_puts(ctx, "}{");
            latex_inlines(ctx, child);
            latex_putc(ctx, '}');
        } else {
            latex_inlines(ctx, child);
        }
        break;
    }
    case YAMD_MD_IMAGE: {
        const char *url = child->url ? child->url : "";
        if (url[0]) {
            latex_puts(ctx, "\\includegraphics[width=\\linewidth]{");
            latex_escape(ctx, url, strlen(url));
            latex_putc(ctx, '}');
        } else {
            latex_inlines(ctx, child);
        }
        break;
    }
    default:
        latex_inlines(ctx, child);
        break;
    }
}

static void latex_inlines(latex_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    if (!node) return;
    for (child = node->first_child; child; child = child->next)
        latex_inline_child(ctx, child);
}

static void latex_block(latex_ctx *ctx, const yamd_md_node *node);

static void latex_blocks(latex_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    for (child = node ? node->first_child : NULL; child; child = child->next)
        latex_block(ctx, child);
}

static const char *latex_heading_command(int level) {
    switch (level) {
    case 1: return "\\section";
    case 2: return "\\subsection";
    case 3: return "\\subsubsection";
    case 4: return "\\paragraph";
    default: return "\\subparagraph";
    }
}

static void latex_verbatim(latex_ctx *ctx, const char *s, size_t len) {
    latex_puts(ctx, "\\begin{verbatim}\n");
    if (s && len) (void)yamd_md_buf_append(&ctx->out, s, len);
    if (!len || s[len - 1] != '\n') latex_putc(ctx, '\n');
    latex_puts(ctx, "\\end{verbatim}\n\n");
}

static void latex_table(latex_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *row, *cell;
    const yamd_md_node *first_row = node->first_child;
    int cols = node->columns, emitted = 0;
    if (cols <= 0 && first_row) {
        for (cell = first_row->first_child; cell; cell = cell->next) cols++;
    }
    if (cols <= 0) cols = 1;
    latex_puts(ctx, "\\begin{tabular}{");
    if (first_row) {
        for (cell = first_row->first_child; cell; cell = cell->next) {
            latex_putc(ctx, cell->align == 2 ? 'c' : cell->align == 3 ? 'r' : 'l');
            emitted++;
        }
    }
    while (emitted < cols) {
        latex_putc(ctx, 'l');
        emitted++;
    }
    latex_puts(ctx, "}\n\\hline\n");
    for (row = node->first_child; row; row = row->next) {
        int first = 1;
        if (row->type != YAMD_MD_TABLE_ROW) continue;
        for (cell = row->first_child; cell; cell = cell->next) {
            if (!first) latex_puts(ctx, " & ");
            latex_inlines(ctx, cell);
            first = 0;
        }
        latex_puts(ctx, " \\\\\n");
        if (row->header) latex_puts(ctx, "\\hline\n");
    }
    latex_puts(ctx, "\\end{tabular}\n\n");
}

static void latex_list(latex_ctx *ctx, const yamd_md_node *node) {
    const yamd_md_node *child;
    int depth = ctx->list_depth;
    if (node->ordered) {
        static const char *const k_counters[4] = { "enumi", "enumii", "enumiii", "enumiv" };
        latex_puts(ctx, "\\begin{enumerate}\n");
        if (node->list_start != 1 && depth >= 0 && depth < 4) {
            latex_puts(ctx, "\\setcounter{");
            latex_puts(ctx, k_counters[depth]);
            latex_puts(ctx, "}{");
            latex_put_int(ctx, node->list_start - 1);
            latex_puts(ctx, "}\n");
        }
    } else {
        latex_puts(ctx, "\\begin{itemize}\n");
    }
    ctx->list_depth = depth + 1;
    for (child = node->first_child; child; child = child->next) {
        const yamd_md_node *sub;
        if (child->type != YAMD_MD_ITEM) continue;
        latex_puts(ctx, "\\item ");
        if (child->task) latex_puts(ctx, child->task == 2 ? "$\\boxtimes$ " : "$\\square$ ");
        for (sub = child->first_child; sub; sub = sub->next) {
            if (sub->type == YAMD_MD_PARAGRAPH) {
                latex_inlines(ctx, sub);
                latex_putc(ctx, '\n');
            } else {
                latex_block(ctx, sub);
            }
        }
    }
    ctx->list_depth = depth;
    latex_puts(ctx, node->ordered ? "\\end{enumerate}\n\n" : "\\end{itemize}\n\n");
}

static void latex_block(latex_ctx *ctx, const yamd_md_node *node) {
    switch (node->type) {
    case YAMD_MD_PARAGRAPH:
        latex_inlines(ctx, node);
        latex_puts(ctx, "\n\n");
        break;
    case YAMD_MD_HEADING:
        latex_puts(ctx, latex_heading_command(node->level));
        latex_putc(ctx, '{');
        latex_inlines(ctx, node);
        latex_puts(ctx, "}\n\n");
        break;
    case YAMD_MD_THEMATIC_BREAK:
        latex_puts(ctx, "\\noindent\\rule{\\linewidth}{0.4pt}\n\n");
        break;
    case YAMD_MD_CODE_BLOCK:
        latex_verbatim(ctx, node->literal ? node->literal : "",
                       node->literal ? node->literal_len : 0);
        break;
    case YAMD_MD_HTML_BLOCK: {
        const char *s = node->literal ? node->literal : "";
        size_t len = node->literal ? node->literal_len : 0, i;
        if (!len) break;
        latex_puts(ctx, "% ");
        for (i = 0; i < len; i++) {
            if (s[i] == '\n') {
                latex_putc(ctx, '\n');
                if (i + 1 < len) latex_puts(ctx, "% ");
            } else {
                latex_putc(ctx, s[i]);
            }
        }
        if (s[len - 1] != '\n') latex_putc(ctx, '\n');
        latex_putc(ctx, '\n');
        break;
    }
    case YAMD_MD_FRONT_MATTER:
    case YAMD_MD_FOOTNOTE_DEF:
        break;
    case YAMD_MD_TOC:
        latex_puts(ctx, "\\tableofcontents\n\n");
        break;
    case YAMD_MD_MATH_BLOCK:
        latex_puts(ctx, "\\[\n");
        if (node->literal && node->literal_len)
            (void)yamd_md_buf_append(&ctx->out, node->literal, node->literal_len);
        if (!node->literal || !node->literal_len || node->literal[node->literal_len - 1] != '\n')
            latex_putc(ctx, '\n');
        latex_puts(ctx, "\\]\n\n");
        break;
    case YAMD_MD_DIAGRAM_BLOCK:
        latex_verbatim(ctx, node->literal ? node->literal : "",
                       node->literal ? node->literal_len : 0);
        break;
    case YAMD_MD_TABLE:
        latex_table(ctx, node);
        break;
    case YAMD_MD_BLOCK_QUOTE:
        if (node->admonition) {
            static const char *const k_titles[] = { "Note", "Tip", "Important", "Warning",
                                                    "Caution" };
            int kind = node->admonition >= 1 && node->admonition <= 5 ? node->admonition : 1;
            latex_puts(ctx, "\\begin{quote}\n\\textbf{");
            latex_puts(ctx, k_titles[kind - 1]);
            latex_puts(ctx, ":}\n");
            latex_blocks(ctx, node);
            latex_puts(ctx, "\\end{quote}\n\n");
        } else {
            latex_puts(ctx, "\\begin{quote}\n");
            latex_blocks(ctx, node);
            latex_puts(ctx, "\\end{quote}\n\n");
        }
        break;
    case YAMD_MD_LIST:
        latex_list(ctx, node);
        break;
    case YAMD_MD_ITEM:
        latex_puts(ctx, "\\item ");
        latex_blocks(ctx, node);
        break;
    default:
        break;
    }
}

int yamd_export_latex(const char *markdown, size_t len, int strict, char **out,
                      size_t *out_len, char *err, size_t err_cap) {
    yamd_md_options mopts;
    yamd_md_document *doc = NULL;
    latex_ctx ctx;
    const yamd_md_node *root;
    int ok = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len) {
        latex_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!markdown && len) {
        latex_error(err, err_cap, "invalid markdown");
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
        latex_error(err, err_cap, "cannot parse markdown");
        return 0;
    }
    yamd_md_settle(doc);
    root = yamd_md_root_const(doc);
    memset(&ctx, 0, sizeof ctx);
    ctx.root = root;
    yamd_md_buf_init(&ctx.out);
    latex_puts(&ctx,
               "\\documentclass{article}\n"
               "\\usepackage[utf8]{inputenc}\n"
               "\\usepackage[T1]{fontenc}\n"
               "\\usepackage{hyperref}\n"
               "\\usepackage{graphicx}\n"
               "\\usepackage{amsmath}\n"
               "\\usepackage[normalem]{ulem}\n"
               "\\usepackage{soul}\n"
               "\\begin{document}\n\n");
    if (root) latex_blocks(&ctx, root);
    latex_puts(&ctx, "\\end{document}\n");
    if (!ctx.out.data) {
        latex_error(err, err_cap, "out of memory");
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

int yamd_export_latex_file(const char *markdown, size_t len, int strict, const char *path,
                           char *err, size_t err_cap) {
    char *tex = NULL;
    size_t tex_len = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        latex_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_latex(markdown, len, strict, &tex, &tex_len, err, err_cap)) return 0;
    ok = yamd_export_write_file(tex, tex_len, path, NULL, NULL, err, err_cap);
    free(tex);
    return ok;
}
