/* The reference HTML renderer. Its output is what the CommonMark and GFM
 * spec tests compare against (docs/06 §6.5.3); the editor itself uses the
 * tree, not this renderer.
 */
#include "core/md_internal.h"

#include <stdlib.h>
#include <string.h>

static int g_tagfilter;
static const yamd_md_node **g_headings;
static size_t g_heading_count;

static int md_tagfilter_at(const char *s, size_t len, size_t i) {
    static const char *const tags[] = { "title", "textarea", "style", "xmp", "iframe",
                                        "noembed", "noframes", "script", "plaintext" };
    size_t j = i + 1;
    size_t start, k;
    if (!g_tagfilter || i >= len || s[i] != '<') return 0;
    if (j < len && s[j] == '/') j++;
    start = j;
    while (j < len && ((s[j] >= 'a' && s[j] <= 'z') || (s[j] >= 'A' && s[j] <= 'Z') ||
                       (s[j] >= '0' && s[j] <= '9'))) {
        j++;
    }
    if (j == start) return 0;
    if (j < len && s[j] != ' ' && s[j] != 9 && s[j] != 10 && s[j] != 13 &&
        s[j] != '>' && s[j] != '/') {
        return 0;
    }
    for (k = 0; k < sizeof tags / sizeof tags[0]; k++) {
        size_t n = strlen(tags[k]);
        size_t p;
        if (j - start != n) continue;
        for (p = 0; p < n; p++) {
            char a = s[start + p];
            char b = tags[k][p];
            if (a >= 'A' && a <= 'Z') a = (char)(a + ('a' - 'A'));
            if (a != b) break;
        }
        if (p == n) return 1;
    }
    return 0;
}

static void md_render_raw_html(const char *s, size_t len, yamd_md_buf *out) {
    size_t i;
    for (i = 0; i < len; i++) {
        if (md_tagfilter_at(s, len, i)) {
            yamd_md_buf_puts(out, "&lt;");
        } else {
            md_buf_putc(out, s[i]);
        }
    }
}

static void md_render_inlines(const yamd_md_node *node, yamd_md_buf *out);
static void md_render_block(const yamd_md_node *node, yamd_md_buf *out);

static void md_render_children(const yamd_md_node *node, yamd_md_buf *out) {
    const yamd_md_node *child;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_TEXT) {
            md_buf_put_escaped_html(out, child->literal ? child->literal : "",
                                    child->literal_len);
        } else if (child->type == YAMD_MD_SOFTBREAK) {
            yamd_md_buf_puts(out, "\n");
        } else if (child->type == YAMD_MD_LINEBREAK) {
            yamd_md_buf_puts(out, "<br />\n");
        } else if (child->type == YAMD_MD_CODE) {
            yamd_md_buf_puts(out, "<code>");
            md_buf_put_escaped_html(out, child->literal ? child->literal : "",
                                    child->literal_len);
            yamd_md_buf_puts(out, "</code>");
        } else if (child->type == YAMD_MD_HTML_INLINE) {
            md_render_raw_html(child->literal ? child->literal : "", child->literal_len, out);
        } else if (child->type == YAMD_MD_EMPH) {
            yamd_md_buf_puts(out, "<em>");
            md_render_inlines(child, out);
            yamd_md_buf_puts(out, "</em>");
        } else if (child->type == YAMD_MD_STRONG) {
            yamd_md_buf_puts(out, "<strong>");
            md_render_inlines(child, out);
            yamd_md_buf_puts(out, "</strong>");
        } else if (child->type == YAMD_MD_DEL) {
            yamd_md_buf_puts(out, "<del>");
            md_render_inlines(child, out);
            yamd_md_buf_puts(out, "</del>");
        } else if (child->type == YAMD_MD_HIGHLIGHT) {
            yamd_md_buf_puts(out, "<mark>");
            md_render_inlines(child, out);
            yamd_md_buf_puts(out, "</mark>");
        } else if (child->type == YAMD_MD_SUB) {
            yamd_md_buf_puts(out, "<sub>");
            md_buf_put_escaped_html(out, child->literal ? child->literal : "",
                                    child->literal_len);
            yamd_md_buf_puts(out, "</sub>");
        } else if (child->type == YAMD_MD_SUP) {
            yamd_md_buf_puts(out, "<sup>");
            md_buf_put_escaped_html(out, child->literal ? child->literal : "",
                                    child->literal_len);
            yamd_md_buf_puts(out, "</sup>");
        } else if (child->type == YAMD_MD_MATH_INLINE) {
            yamd_md_buf_puts(out, "<span class=\"math\">");
            md_buf_put_escaped_html(out, child->literal ? child->literal : "",
                                    child->literal_len);
            yamd_md_buf_puts(out, "</span>");
        } else if (child->type == YAMD_MD_FOOTNOTE_REF) {
            const char *label = child->label ? child->label : "";
            yamd_md_buf_puts(out, "<sup><a href=\"#fn:");
            md_buf_put_escaped_html(out, label, strlen(label));
            yamd_md_buf_puts(out, "\" id=\"fnref:");
            md_buf_put_escaped_html(out, label, strlen(label));
            yamd_md_buf_puts(out, "\">");
            md_buf_put_uint(out, (unsigned int)(child->level > 0 ? child->level : 1));
            yamd_md_buf_puts(out, "</a></sup>");
        } else if (child->type == YAMD_MD_LINK) {
            yamd_md_buf_puts(out, "<a href=\"");
            md_buf_put_escaped_url(out, child->url ? child->url : "",
                                   child->url ? strlen(child->url) : 0);
            md_buf_putc(out, '"');
            if (child->title) {
                yamd_md_buf_puts(out, " title=\"");
                md_buf_put_escaped_html(out, child->title, strlen(child->title));
                md_buf_putc(out, '"');
            }
            md_buf_putc(out, '>');
            md_render_inlines(child, out);
            yamd_md_buf_puts(out, "</a>");
        } else if (child->type == YAMD_MD_IMAGE) {
            yamd_md_buf_puts(out, "<img src=\"");
            md_buf_put_escaped_url(out, child->url ? child->url : "",
                                   child->url ? strlen(child->url) : 0);
            yamd_md_buf_puts(out, "\" alt=\"");
            {
                yamd_md_buf alt;
                yamd_md_buf_init(&alt);
                {
                    const yamd_md_node *sub;
                    for (sub = child->first_child; sub; sub = sub->next) {
                        if (sub->type == YAMD_MD_TEXT || sub->type == YAMD_MD_CODE ||
                            sub->type == YAMD_MD_HTML_INLINE) {
                            yamd_md_buf_append(&alt, sub->literal ? sub->literal : "",
                                               sub->literal_len);
                        } else if (sub->type == YAMD_MD_SOFTBREAK ||
                                   sub->type == YAMD_MD_LINEBREAK) {
                            md_buf_putc(&alt, ' ');
                        } else {
                            md_render_inlines(sub, &alt);
                        }
                    }
                }
                md_buf_put_escaped_html(out, alt.data ? alt.data : "", alt.len);
                yamd_md_buf_free(&alt);
            }
            md_buf_putc(out, '"');
            if (child->title) {
                yamd_md_buf_puts(out, " title=\"");
                md_buf_put_escaped_html(out, child->title, strlen(child->title));
                md_buf_putc(out, '"');
            }
            yamd_md_buf_puts(out, " />");
        } else {
            md_render_inlines(child, out);
        }
    }
}

static void md_render_inlines(const yamd_md_node *node, yamd_md_buf *out) {
    md_render_children(node, out);
}

static void md_render_info_language(const char *info, size_t len, yamd_md_buf *out) {
    size_t start = 0;
    size_t end = len;
    size_t i;
    yamd_md_buf decoded;
    while (start < end && (info[start] == ' ' || info[start] == '\t')) start++;
    while (end > start && (info[end - 1] == ' ' || info[end - 1] == '\t')) end--;
    for (i = start; i < end; i++) {
        if (info[i] == ' ' || info[i] == '\t') {
            end = i;
            break;
        }
    }
    yamd_md_buf_init(&decoded);
    i = start;
    while (i < end) {
        if (info[i] == '\\' && i + 1 < end && md_is_ascii_punct((unsigned char)info[i + 1])) {
            md_buf_putc(&decoded, info[i + 1]);
            i += 2;
        } else if (info[i] == '&') {
            size_t used = md_decode_entity(info, i, end, &decoded);
            if (used) i += used;
            else md_buf_putc(&decoded, info[i++]);
        } else {
            md_buf_putc(&decoded, info[i++]);
        }
    }
    md_buf_put_escaped_html(out, decoded.data ? decoded.data : "", decoded.len);
    yamd_md_buf_free(&decoded);
}

static void md_render_checkbox(int task, yamd_md_buf *out) {
    if (task == 2) {
        yamd_md_buf_puts(out, "<input checked=\"\" disabled=\"\" type=\"checkbox\"> ");
    } else {
        yamd_md_buf_puts(out, "<input disabled=\"\" type=\"checkbox\"> ");
    }
}

static void md_render_item(const yamd_md_node *node, yamd_md_buf *out) {
    yamd_md_buf inner;
    const yamd_md_node *child;
    const yamd_md_node *last;
    int tight = node->parent && node->parent->tight;

    yamd_md_buf_init(&inner);
    for (child = node->first_child; child; child = child->next) {
        if (child == node->first_child && child->type == YAMD_MD_PARAGRAPH && node->task) {
            if (!tight) yamd_md_buf_puts(&inner, "<p>");
            md_render_checkbox(node->task, &inner);
            md_render_inlines(child, &inner);
            if (!tight) yamd_md_buf_puts(&inner, "</p>");
            md_buf_putc(&inner, 10);
        } else if (tight && child->type == YAMD_MD_PARAGRAPH) {
            md_render_inlines(child, &inner);
            md_buf_putc(&inner, 10);
        } else {
            md_render_block(child, &inner);
        }
    }
    last = node->last_child;
    if (tight && last && last->type == YAMD_MD_PARAGRAPH && inner.len > 0 &&
        inner.data[inner.len - 1] == '\n') {
        inner.len--;
        inner.data[inner.len] = '\0';
    }
    if (!node->first_child) {
        yamd_md_buf_puts(out, "<li></li>");
        md_buf_putc(out, 10);
    } else if (tight && node->first_child->type == YAMD_MD_PARAGRAPH) {
        yamd_md_buf_puts(out, "<li>");
        yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
        yamd_md_buf_puts(out, "</li>");
        md_buf_putc(out, 10);
    } else {
        yamd_md_buf_puts(out, "<li>");
        md_buf_putc(out, 10);
        yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
        yamd_md_buf_puts(out, "</li>");
        md_buf_putc(out, 10);
    }
    yamd_md_buf_free(&inner);
}

static void md_collect_headings(const yamd_md_node *node, const yamd_md_node ***items,
                                size_t *count, size_t *cap) {
    const yamd_md_node *child;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_HEADING) {
            if (*count == *cap) {
                size_t next = *cap ? *cap * 2 : 16;
                const yamd_md_node **grown =
                    (const yamd_md_node **)realloc((void *)*items, next * sizeof *grown);
                if (!grown) return;
                *items = grown;
                *cap = next;
            }
            (*items)[(*count)++] = child;
        } else if (child->type == YAMD_MD_BLOCK_QUOTE || child->type == YAMD_MD_LIST ||
                   child->type == YAMD_MD_ITEM) {
            md_collect_headings(child, items, count, cap);
        }
    }
}

static void md_heading_text(const yamd_md_node *node, yamd_md_buf *out) {
    const yamd_md_node *child;
    if (node->type == YAMD_MD_TEXT || node->type == YAMD_MD_CODE) {
        yamd_md_buf_append(out, node->literal ? node->literal : "", node->literal_len);
        return;
    }
    if (node->type == YAMD_MD_SOFTBREAK || node->type == YAMD_MD_LINEBREAK) {
        md_buf_putc(out, ' ');
        return;
    }
    if (node->type == YAMD_MD_FOOTNOTE_REF) return;
    for (child = node->first_child; child; child = child->next) md_heading_text(child, out);
}

static void md_render_toc_level(yamd_md_buf *out, size_t *index, int level) {
    yamd_md_buf_puts(out, "<ul>");
    md_buf_putc(out, 10);
    while (*index < g_heading_count) {
        const yamd_md_node *heading = g_headings[*index];
        if (heading->level < level) break;
        if (heading->level > level) {
            md_render_toc_level(out, index, heading->level);
            continue;
        }
        yamd_md_buf_puts(out, "<li><a href=\"#");
        md_buf_put_escaped_html(out, heading->anchor ? heading->anchor : "section",
                                strlen(heading->anchor ? heading->anchor : "section"));
        yamd_md_buf_puts(out, "\">");
        {
            yamd_md_buf text;
            yamd_md_buf_init(&text);
            md_heading_text(heading, &text);
            md_buf_put_escaped_html(out, text.data ? text.data : "", text.len);
            yamd_md_buf_free(&text);
        }
        yamd_md_buf_puts(out, "</a>");
        (*index)++;
        if (*index < g_heading_count && g_headings[*index]->level > level) {
            md_buf_putc(out, 10);
            md_render_toc_level(out, index, g_headings[*index]->level);
        }
        yamd_md_buf_puts(out, "</li>");
        md_buf_putc(out, 10);
    }
    yamd_md_buf_puts(out, "</ul>");
    md_buf_putc(out, 10);
}

static void md_render_toc(yamd_md_buf *out) {
    size_t index = 0;
    if (g_heading_count == 0) return;
    md_render_toc_level(out, &index, g_headings[0]->level);
}

static void md_render_block(const yamd_md_node *node, yamd_md_buf *out) {
    switch (node->type) {
    case YAMD_MD_PARAGRAPH:
        yamd_md_buf_puts(out, "<p>");
        md_render_inlines(node, out);
        yamd_md_buf_puts(out, "</p>\n");
        break;
    case YAMD_MD_HEADING:
        yamd_md_buf_puts(out, "<h");
        md_buf_put_uint(out, (unsigned int)node->level);
        if (node->anchor) {
            yamd_md_buf_puts(out, " id=\"");
            md_buf_put_escaped_html(out, node->anchor, strlen(node->anchor));
            md_buf_putc(out, '"');
        }
        md_buf_putc(out, '>');
        md_render_inlines(node, out);
        yamd_md_buf_puts(out, "</h");
        md_buf_put_uint(out, (unsigned int)node->level);
        yamd_md_buf_puts(out, ">");
        md_buf_putc(out, 10);
        break;
    case YAMD_MD_THEMATIC_BREAK:
        yamd_md_buf_puts(out, "<hr />\n");
        break;
    case YAMD_MD_DIAGRAM_BLOCK:
        yamd_md_buf_puts(out, "<div class=\"diagram ");
        md_render_info_language(node->info, node->info_len, out);
        yamd_md_buf_puts(out, "\">");
        md_buf_put_escaped_html(out, node->literal ? node->literal : "", node->literal_len);
        yamd_md_buf_puts(out, "</div>");
        md_buf_putc(out, 10);
        break;
    case YAMD_MD_CODE_BLOCK:
        yamd_md_buf_puts(out, "<pre><code");
        if (node->info && node->info_len) {
            yamd_md_buf_puts(out, " class=\"language-");
            md_render_info_language(node->info, node->info_len, out);
            md_buf_putc(out, '"');
        }
        md_buf_putc(out, '>');
        md_buf_put_escaped_html(out, node->literal ? node->literal : "", node->literal_len);
        yamd_md_buf_puts(out, "</code></pre>\n");
        break;
    case YAMD_MD_FRONT_MATTER:
        break;
    case YAMD_MD_TOC:
        md_render_toc(out);
        break;
    case YAMD_MD_MATH_BLOCK:
        yamd_md_buf_puts(out, "<div class=\"math\">");
        md_buf_put_escaped_html(out, node->literal ? node->literal : "", node->literal_len);
        yamd_md_buf_puts(out, "</div>");
        md_buf_putc(out, 10);
        break;
    case YAMD_MD_FOOTNOTE_DEF:
        break;
    case YAMD_MD_HTML_BLOCK:
        if (node->literal) md_render_raw_html(node->literal, node->literal_len, out);
        break;
    case YAMD_MD_TABLE: {
        const yamd_md_node *row;
        int body_open = 0;
        yamd_md_buf_puts(out, "<table>");
        md_buf_putc(out, 10);
        for (row = node->first_child; row; row = row->next) {
            if (row->header) {
                yamd_md_buf_puts(out, "<thead>");
                md_buf_putc(out, 10);
            } else if (!body_open) {
                yamd_md_buf_puts(out, "<tbody>");
                md_buf_putc(out, 10);
                body_open = 1;
            }
            md_render_block(row, out);
            if (row->header) {
                yamd_md_buf_puts(out, "</thead>");
                md_buf_putc(out, 10);
            }
        }
        if (body_open) {
            yamd_md_buf_puts(out, "</tbody>");
            md_buf_putc(out, 10);
        }
        yamd_md_buf_puts(out, "</table>");
        md_buf_putc(out, 10);
        break;
    }
    case YAMD_MD_TABLE_ROW: {
        const yamd_md_node *cell;
        yamd_md_buf_puts(out, "<tr>");
        md_buf_putc(out, 10);
        for (cell = node->first_child; cell; cell = cell->next) {
            const char *tag = node->header ? "th" : "td";
            yamd_md_buf_puts(out, "<");
            yamd_md_buf_puts(out, tag);
            if (cell->align) {
                yamd_md_buf_puts(out, " align=\"");
                yamd_md_buf_puts(out, cell->align == 1 ? "left" : cell->align == 2 ? "center" : "right");
                md_buf_putc(out, '"');
            }
            md_buf_putc(out, '>');
            md_render_inlines(cell, out);
            yamd_md_buf_puts(out, "</");
            yamd_md_buf_puts(out, tag);
            md_buf_putc(out, '>');
            md_buf_putc(out, 10);
        }
        yamd_md_buf_puts(out, "</tr>");
        md_buf_putc(out, 10);
        break;
    }
    case YAMD_MD_BLOCK_QUOTE:
        if (node->admonition) {
            static const char *const names[] = { "note", "tip", "important", "warning",
                                                 "caution" };
            static const char *const titles[] = { "Note", "Tip", "Important", "Warning",
                                                  "Caution" };
            int kind = node->admonition >= 1 && node->admonition <= 5 ? node->admonition : 1;
            yamd_md_buf_puts(out, "<div class=\"admonition ");
            yamd_md_buf_puts(out, names[kind - 1]);
            yamd_md_buf_puts(out, "\">");
            md_buf_putc(out, 10);
            yamd_md_buf_puts(out, "<p class=\"admonition-title\">");
            yamd_md_buf_puts(out, titles[kind - 1]);
            yamd_md_buf_puts(out, "</p>");
            md_buf_putc(out, 10);
            {
                const yamd_md_node *child;
                for (child = node->first_child; child; child = child->next) {
                    md_render_block(child, out);
                }
            }
            yamd_md_buf_puts(out, "</div>");
            md_buf_putc(out, 10);
        } else {
            yamd_md_buf_puts(out, "<blockquote>\n");
            {
                const yamd_md_node *child;
                for (child = node->first_child; child; child = child->next) {
                    md_render_block(child, out);
                }
            }
            yamd_md_buf_puts(out, "</blockquote>\n");
        }
        break;
    case YAMD_MD_LIST:
        if (node->ordered) {
            yamd_md_buf_puts(out, "<ol");
            if (node->list_start != 1) {
                yamd_md_buf_puts(out, " start=\"");
                md_buf_put_uint(out, (unsigned int)node->list_start);
                md_buf_putc(out, '"');
            }
            yamd_md_buf_puts(out, ">\n");
        } else {
            yamd_md_buf_puts(out, "<ul>\n");
        }
        {
            const yamd_md_node *child;
            for (child = node->first_child; child; child = child->next) {
                md_render_item(child, out);
            }
        }
        if (node->ordered) yamd_md_buf_puts(out, "</ol>");
        else yamd_md_buf_puts(out, "</ul>");
        md_buf_putc(out, 10);
        break;
    case YAMD_MD_ITEM:
        md_render_item(node, out);
        break;
    default:
        break;
    }
}

static void md_render_footnotes(const yamd_md_document *doc, yamd_md_buf *out) {
    const struct md_footnote *entry = doc->footnotes;
    if (!entry) return;
    yamd_md_buf_puts(out, "<hr />");
    md_buf_putc(out, 10);
    yamd_md_buf_puts(out, "<ol>");
    md_buf_putc(out, 10);
    while (entry) {
        const char *label = entry->label ? entry->label : "";
        yamd_md_buf_puts(out, "<li id=\"fn:");
        md_buf_put_escaped_html(out, label, strlen(label));
        yamd_md_buf_puts(out, "\">");
        md_render_inlines(entry->node, out);
        yamd_md_buf_puts(out, " <a href=\"#fnref:");
        md_buf_put_escaped_html(out, label, strlen(label));
        yamd_md_buf_puts(out, "\">↩</a></li>");
        md_buf_putc(out, 10);
        entry = entry->next;
    }
    yamd_md_buf_puts(out, "</ol>");
    md_buf_putc(out, 10);
}

void yamd_md_render_html(const yamd_md_document *doc, yamd_md_buf *out) {
    const yamd_md_node *child;
    const yamd_md_node **headings = NULL;
    size_t heading_count = 0, heading_cap = 0;
    if (!doc || !doc->root) return;
    g_tagfilter = doc->options.tagfilter;
    md_collect_headings(doc->root, &headings, &heading_count, &heading_cap);
    g_headings = headings;
    g_heading_count = heading_count;
    for (child = doc->root->first_child; child; child = child->next) {
        md_render_block(child, out);
    }
    md_render_footnotes(doc, out);
    free((void *)headings);
    g_headings = NULL;
    g_heading_count = 0;
}
