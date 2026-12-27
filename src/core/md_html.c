/* The reference HTML renderer. Its output is what the CommonMark and GFM
 * spec tests compare against (docs/06 §6.5.3); the editor itself uses the
 * tree, not this renderer.
 */
#include "core/md_internal.h"

#include "core/diag.h"
#include "core/math.h"
#include "core/theme.h"
#include "core/visual_svg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_tagfilter;
/* Export mode: raw HTML is escaped and URL schemes are checked. */
static int g_export;
/* FR-MD-004: set per render from export options (export) or doc->options
 * (yamd_md_render_html); default output is byte-identical when both are 0. */
static int g_preserve_softbreak;
static int g_preserve_spaces;
static int (*g_image_url)(void *user, const char *url, size_t len, yamd_md_buf *out);
static void *g_image_user;
static const yamd_theme *g_svg_theme;
static const yamd_md_node **g_headings;
static size_t g_heading_count;
static char **g_anchors;
static size_t g_anchor_count;
static size_t g_heading_cursor;

/* ---- formula numbering (FR-MATH-004) ----
 *
 * Two passes over the document. The first walks the blocks in document order and
 * decides which display formulas get a number and what each `\label` maps to; the
 * second renders and picks the numbers up from that table. The numbers live here
 * rather than in the tree so that an option change or an edit elsewhere does not
 * have to touch the parse result - the same reason heading anchors and footnote
 * numbers are handed out at render time rather than during parse.
 *
 * Like the anchor state above, these are file statics, so rendering is not
 * re-entrant. That is the existing contract of this renderer, not a new one. */
typedef struct md_eq_label {
    char *name;
    unsigned int number;
    /* Position in the definition order, used to break ties when two formulas
     * carry the same label. */
    size_t order;
} md_eq_label;

static md_eq_label *g_eq_labels;
static size_t g_eq_label_count;
static size_t g_eq_label_cap;
/* The numbered blocks, in document order, so the render pass does not have to
 * repeat the "does this one get a number" decision. */
static const yamd_md_node **g_eq_blocks;
static unsigned int *g_eq_numbers;
static size_t g_eq_block_count;
static size_t g_eq_block_cap;
static size_t g_eq_cursor;
static int g_eq_mode;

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
    if (g_export) {
        md_buf_put_escaped_html(out, s, len);
        return;
    }
    for (i = 0; i < len; i++) {
        if (md_tagfilter_at(s, len, i)) {
            yamd_md_buf_puts(out, "&lt;");
        } else {
            md_buf_putc(out, s[i]);
        }
    }
}

/* ---- formula numbering ---- */

/* Matches `\label{name}` or `\ref{name}` at `s[i]` and reports the name's offset
 * and length plus the offset just past the closing brace. A name cannot contain
 * a brace, so the scan stops at either brace and no depth counter is needed; the
 * command name has to be followed directly by '{', which is also what keeps
 * `\labelsep` from matching `\label`. */
static int md_eq_command(const char *s, size_t len, size_t i, const char *command,
                         size_t *name_start, size_t *name_len, size_t *after) {
    size_t n = strlen(command);
    size_t j;
    if (i + n + 2 > len) return 0;
    if (memcmp(s + i, command, n) != 0) return 0;
    if (s[i + n] != '{') return 0;
    j = i + n + 1;
    while (j < len && s[j] != '}' && s[j] != '{') j++;
    if (j >= len || s[j] != '}') return 0;
    *name_start = i + n + 1;
    *name_len = j - (i + n + 1);
    *after = j + 1;
    return 1;
}

/* The labels are sorted by name after the first pass and searched with a binary
 * search, because a document that uses references heavily resolves each one
 * against the whole table: a linear scan made rendering quadratic, which showed
 * up as 0.24 ms for a hundred formulas but 10.6 ms for a thousand. */
static int md_eq_label_order(const void *a, const void *b) {
    const md_eq_label *x = (const md_eq_label *)a;
    const md_eq_label *y = (const md_eq_label *)b;
    int cmp = strcmp(x->name, y->name);
    if (cmp != 0) return cmp;
    /* Equal names sort by definition order, so the de-duplication below keeps the
     * first definition. */
    return x->order < y->order ? -1 : x->order > y->order ? 1 : 0;
}

static const unsigned int *md_eq_lookup(const char *name, size_t len) {
    size_t lo = 0, hi = g_eq_label_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const char *candidate = g_eq_labels[mid].name;
        size_t candidate_len = strlen(candidate);
        int cmp = memcmp(candidate, name, candidate_len < len ? candidate_len : len);
        if (cmp == 0) cmp = candidate_len < len ? -1 : candidate_len > len ? 1 : 0;
        if (cmp == 0) return &g_eq_labels[mid].number;
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

/* Sorts the table and drops duplicate names, keeping the first definition. LaTeX
 * lets the last one win and warns; a document that labels two formulas the same
 * way is broken either way, and the first one is the one the reader reaches
 * first. */
static void md_eq_sort_labels(void) {
    size_t i, kept = 0;
    if (g_eq_label_count < 2) return;
    qsort(g_eq_labels, g_eq_label_count, sizeof *g_eq_labels, md_eq_label_order);
    for (i = 0; i < g_eq_label_count; i++) {
        if (kept > 0 && strcmp(g_eq_labels[kept - 1].name, g_eq_labels[i].name) == 0) {
            free(g_eq_labels[i].name);
            continue;
        }
        g_eq_labels[kept++] = g_eq_labels[i];
    }
    g_eq_label_count = kept;
}

static int md_eq_register(const char *name, size_t len, unsigned int number) {
    char *copy;
    if (len == 0) return 1;
    if (g_eq_label_count == g_eq_label_cap) {
        size_t cap = g_eq_label_cap ? g_eq_label_cap * 2 : 8;
        md_eq_label *grown = (md_eq_label *)realloc(g_eq_labels, cap * sizeof *grown);
        if (!grown) return 0;
        g_eq_labels = grown;
        g_eq_label_cap = cap;
    }
    copy = (char *)malloc(len + 1);
    if (!copy) return 0;
    memcpy(copy, name, len);
    copy[len] = '\0';
    g_eq_labels[g_eq_label_count].name = copy;
    g_eq_labels[g_eq_label_count].number = number;
    g_eq_labels[g_eq_label_count].order = g_eq_label_count;
    g_eq_label_count++;
    return 1;
}

static int md_eq_remember_block(const yamd_md_node *node, unsigned int number) {
    if (g_eq_block_count == g_eq_block_cap) {
        size_t cap = g_eq_block_cap ? g_eq_block_cap * 2 : 8;
        const yamd_md_node **blocks =
            (const yamd_md_node **)realloc(g_eq_blocks, cap * sizeof *blocks);
        unsigned int *numbers;
        if (!blocks) return 0;
        g_eq_blocks = blocks;
        numbers = (unsigned int *)realloc(g_eq_numbers, cap * sizeof *numbers);
        if (!numbers) return 0;
        g_eq_numbers = numbers;
        g_eq_block_cap = cap;
    }
    g_eq_blocks[g_eq_block_count] = node;
    g_eq_numbers[g_eq_block_count] = number;
    g_eq_block_count++;
    return 1;
}

/* Assigns the numbers, in document order, to the display formulas that the mode
 * says are numbered, and records what each `\label` maps to.
 *
 * Footnote definitions are skipped: their bodies are rendered at the end of the
 * document, so numbering them here would hand out a number in one position and
 * print it in another. An AMS footnote cannot hold a numbered equation either. */
static void md_number_formulas(const yamd_md_node *node, int mode) {
    const yamd_md_node *child;
    if (!node) return;
    if (node->type == YAMD_MD_FOOTNOTE_DEF) return;
    if (node->type == YAMD_MD_MATH_BLOCK) {
        const char *s = node->literal ? node->literal : "";
        size_t len = node->literal ? node->literal_len : 0;
        size_t i;
        unsigned int number = 0;
        for (i = 0; i < len; i++) {
            size_t name_start, name_len, after;
            if (s[i] != '\\') continue;
            if (!md_eq_command(s, len, i, "\\label", &name_start, &name_len, &after)) continue;
            /* The first label is what makes a block numbered in LABELLED mode,
             * so the number is taken here rather than before the scan. */
            if (number == 0) {
                if (!md_eq_remember_block(node, (unsigned int)(g_eq_block_count + 1))) return;
                number = (unsigned int)g_eq_block_count;
            }
            md_eq_register(s + name_start, name_len, number);
            i = after - 1;
        }
        /* No label and the mode numbers everything: the block still counts,
         * because ALL means every display formula gets a number. */
        if (number == 0 && mode == YAMD_MD_MATH_NUMBER_ALL) {
            md_eq_remember_block(node, (unsigned int)(g_eq_block_count + 1));
        }
    }
    for (child = node->first_child; child; child = child->next) md_number_formulas(child, mode);
}

/* Escapes ordinary text for HTML. With `preserve_spaces` on, runs of N >= 2
 * ASCII spaces emit `' '` and `"&nbsp;"` alternately (N=2 -> `" &nbsp;"`), so
 * browsers cannot fold the run and every space still has one space of width;
 * N=1 stays a plain `' '`. `&nbsp;` is appended literally, never re-escaped,
 * and `&`, `<`, `>` and `"` outside space runs still go through HTML escaping.
 * Code spans, `<pre>` and TeX pass preserve_spaces = 0. */
static void md_put_escaped_text(yamd_md_buf *out, const char *s, size_t len,
                                int preserve_spaces) {
    size_t i = 0;
    if (!preserve_spaces) {
        md_buf_put_escaped_html(out, s, len);
        return;
    }
    while (i < len) {
        if (s[i] == ' ') {
            size_t end = i;
            size_t k;
            while (end < len && s[end] == ' ') end++;
            for (k = i; k < end; k++) {
                if ((k - i) % 2 == 0) md_buf_putc(out, ' ');
                else yamd_md_buf_puts(out, "&nbsp;");
            }
            i = end;
        } else {
            size_t start = i;
            while (i < len && s[i] != ' ') i++;
            md_buf_put_escaped_html(out, s + start, i - start);
        }
    }
}

/* Writes TeX into the output. With numbering on, `\ref{name}` becomes the number
 * of the formula it names and `\label{...}` is dropped from a formula: a label is
 * metadata, the layout gives it zero width, and MathJax would print it. Outside a
 * formula the label text is left alone - `\label` in running text is prose, not a
 * command.
 *
 * An unresolved name is left exactly as written. A silent "?" hides the typo at
 * the place where the author is not looking; `\ref{eq:typo}` in the output points
 * straight at it. */
static void md_put_tex(yamd_md_buf *out, const char *s, size_t len, int strip_labels,
                       int preserve_spaces) {
    size_t i = 0, run = 0;
    if (!s || len == 0) return;
    if (g_eq_mode == YAMD_MD_MATH_NUMBER_NONE) {
        md_put_escaped_text(out, s, len, preserve_spaces);
        return;
    }
    while (i < len) {
        size_t name_start, name_len, after;
        if (s[i] != '\\') {
            i++;
            continue;
        }
        if (strip_labels && md_eq_command(s, len, i, "\\label", &name_start, &name_len, &after)) {
            if (run < i) md_put_escaped_text(out, s + run, i - run, preserve_spaces);
            i = after;
            run = i;
            continue;
        }
        if (md_eq_command(s, len, i, "\\ref", &name_start, &name_len, &after)) {
            const unsigned int *number = md_eq_lookup(s + name_start, name_len);
            if (number) {
                if (run < i) md_put_escaped_text(out, s + run, i - run, preserve_spaces);
                md_buf_putc(out, '(');
                md_buf_put_uint(out, *number);
                md_buf_putc(out, ')');
                i = after;
                run = i;
                continue;
            }
            i = after;
            continue;
        }
        i++;
    }
    if (run < len) md_put_escaped_text(out, s + run, len - run, preserve_spaces);
}

static int md_ascii_ieq(const char *s, size_t len, const char *lower) {
    size_t i, n = strlen(lower);
    if (len != n) return 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
        if (c != (unsigned char)lower[i]) return 0;
    }
    return 1;
}

/* A URL is safe for export unless it names an executable scheme. data: is
 * allowed only for raster image data URLs on <img> (never SVG, never links).
 * Leading control/space bytes are skipped the way browsers do before looking
 * for a scheme; anything without a scheme before / ? # is relative. */
static int md_url_safe(const char *s, size_t len, int image) {
    size_t i = 0, start, colon, p, mstart, mlen;
    static const char *const ok_types[] = {"png", "jpeg", "jpg", "gif", "webp", "bmp", "avif"};
    size_t k;

    if (!s || len == 0) return 1;
    while (i < len && (unsigned char)s[i] <= 0x20) i++;
    start = i;
    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        if (c == ':') break;
        if (c == '/' || c == '?' || c == '#') return 1;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '+' || c == '-' || c == '.'))
            return 1;
        i++;
    }
    if (i >= len) return 1;
    colon = i;
    if (md_ascii_ieq(s + start, colon - start, "javascript")) return 0;
    if (md_ascii_ieq(s + start, colon - start, "vbscript")) return 0;
    if (md_ascii_ieq(s + start, colon - start, "data")) {
        if (!image) return 0;
        p = colon + 1;
        while (p < len && (unsigned char)s[p] <= 0x20) p++;
        if (p + 6 > len || !md_ascii_ieq(s + p, 6, "image/")) return 0;
        p += 6;
        mstart = p;
        while (p < len && s[p] != ';' && s[p] != ',' && (unsigned char)s[p] > 0x20) p++;
        mlen = p - mstart;
        for (k = 0; k < sizeof ok_types / sizeof ok_types[0]; k++) {
            if (md_ascii_ieq(s + mstart, mlen, ok_types[k])) return 1;
        }
        return 0;
    }
    return 1;
}

static void md_put_url(yamd_md_buf *out, const char *s, size_t len, int image) {
    if (g_export && !md_url_safe(s, len, image)) {
        yamd_md_buf_puts(out, "#");
        return;
    }
    md_buf_put_escaped_url(out, s, len);
}

static void md_render_inlines(const yamd_md_node *node, yamd_md_buf *out);
static void md_render_block(const yamd_md_node *node, yamd_md_buf *out);

static void md_render_children(const yamd_md_node *node, yamd_md_buf *out) {
    const yamd_md_node *child;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_TEXT) {
            md_put_tex(out, child->literal ? child->literal : "",
                       child->literal ? child->literal_len : 0, 0, g_preserve_spaces);
        } else if (child->type == YAMD_MD_SOFTBREAK) {
            yamd_md_buf_puts(out, g_preserve_softbreak ? "<br>\n" : "\n");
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
            md_put_tex(out, child->literal ? child->literal : "",
                       child->literal ? child->literal_len : 0, 1, 0);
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
            md_put_url(out, child->url ? child->url : "",
                       child->url ? strlen(child->url) : 0, 0);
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
            const char *img_url = child->url ? child->url : "";
            size_t img_len = child->url ? strlen(child->url) : 0;
            yamd_md_buf_puts(out, "<img src=\"");
            if (g_export && g_image_url) {
                yamd_md_buf rewritten;
                yamd_md_buf_init(&rewritten);
                if (g_image_url(g_image_user, img_url, img_len, &rewritten)) {
                    md_put_url(out, rewritten.data ? rewritten.data : "",
                               rewritten.data ? rewritten.len : 0, 1);
                } else {
                    md_put_url(out, img_url, img_len, 1);
                }
                yamd_md_buf_free(&rewritten);
            } else {
                md_put_url(out, img_url, img_len, 1);
            }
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

/* ---- heading anchors ----
 *
 * An anchor id is not stored in the tree: its value depends on every heading
 * before it (duplicates get -1, -2 …), so keeping it on the node would make the
 * tree carry document-wide state and force a full re-parse for every edit
 * (docs/04 §4.4.9 keeps the id in the outline index instead). The renderer
 * derives the ids from the tree here; the outline index computes the same
 * strings with the same rule.
 *
 * The set only has to answer "has this id been handed out already", so it is a
 * flat open-addressed table. Entries are stored as offsets into the id buffer
 * (plus one, so zero means free) rather than as pointers: the buffer grows and
 * moves while ids are appended, and a stored pointer would dangle on the next
 * reallocation. */

typedef struct md_anchor_set {
    size_t *slot;
    size_t cap;
    size_t count;
} md_anchor_set;

static size_t md_anchor_hash(const char *text) {
    size_t hash = 2166136261u;
    while (*text) {
        hash ^= (size_t)(unsigned char)*text++;
        hash *= 16777619u;
    }
    return hash;
}

static void md_anchor_set_free(md_anchor_set *set) {
    free(set->slot);
    set->slot = NULL;
    set->cap = 0;
    set->count = 0;
}

/* Grows until the table has room for one more entry; a load factor of one half
 * keeps probing short without a resize per insert. */
static int md_anchor_set_grow(md_anchor_set *set, const yamd_md_buf *store, size_t needed) {
    size_t cap = set->cap ? set->cap : 64;
    size_t *slot;
    size_t i;
    while (cap < needed * 2) cap *= 2;
    slot = (size_t *)calloc(cap, sizeof *slot);
    if (!slot) return 0;
    for (i = 0; i < set->cap; i++) {
        size_t at;
        if (!set->slot[i]) continue;
        at = md_anchor_hash(store->data + (set->slot[i] - 1)) & (cap - 1);
        while (slot[at]) at = (at + 1) & (cap - 1);
        slot[at] = set->slot[i];
    }
    free(set->slot);
    set->slot = slot;
    set->cap = cap;
    return 1;
}

/* 1 when the id at `offset` in `store` was new and is now owned by the set, 0
 * when it was already handed out, -1 when the table could not grow. The caller
 * must tell 0 from -1: retrying a suffix on an allocation failure would spin
 * forever. `store` must hold the terminating NUL of that id. */
static int md_anchor_set_add(md_anchor_set *set, const yamd_md_buf *store, size_t offset) {
    size_t at;
    const char *text = store->data + offset;
    if (set->count + 1 > set->cap / 2 &&
        !md_anchor_set_grow(set, store, set->count + 1)) return -1;
    at = md_anchor_hash(text) & (set->cap - 1);
    while (set->slot[at]) {
        if (strcmp(store->data + (set->slot[at] - 1), text) == 0) return 0;
        at = (at + 1) & (set->cap - 1);
    }
    set->slot[at] = offset + 1;
    set->count++;
    return 1;
}

/* The base id of a heading: ASCII letters lowercased, runs of space, tab and
 * hyphen folded to one hyphen, everything else dropped. */
static void md_anchor_base(const yamd_md_node *heading, yamd_md_buf *slug) {
    yamd_md_buf plain;
    size_t i;
    yamd_md_buf_init(&plain);
    md_heading_text(heading, &plain);
    for (i = 0; i < plain.len; i++) {
        unsigned char c = (unsigned char)plain.data[i];
        if (c >= 0x80) {
            md_buf_putc(slug, (char)c);
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            md_buf_putc(slug, (char)c);
        } else if (c >= 'A' && c <= 'Z') {
            md_buf_putc(slug, (char)(c + ('a' - 'A')));
        } else if (c == ' ' || c == '\t' || c == '-') {
            if (slug->len > 0 && slug->data[slug->len - 1] != '-') md_buf_putc(slug, '-');
        }
    }
    while (slug->len > 0 && slug->data[slug->len - 1] == '-') slug->len--;
    if (slug->len == 0) yamd_md_buf_puts(slug, "section");
    yamd_md_buf_free(&plain);
}

/* Builds one id per heading, in document order. The ids are appended to
 * `store`; the returned array points into it and stays valid until the buffer
 * is freed, i.e. until the render that produced it ends. */
static char **md_build_anchors(const yamd_md_node **headings, size_t count,
                              md_anchor_set *seen, yamd_md_buf *store) {
    char **anchors;
    size_t *offsets;
    size_t i;
    if (count == 0) return (char **)calloc(1, sizeof(char *));
    anchors = (char **)calloc(count, sizeof *anchors);
    offsets = (size_t *)calloc(count, sizeof *offsets);
    if (!anchors || !offsets) {
        free(anchors);
        free(offsets);
        return NULL;
    }
    for (i = 0; i < count; i++) {
        yamd_md_buf slug;
        yamd_md_buf_init(&slug);
        md_anchor_base(headings[i], &slug);
        if (!slug.data) {
            free(anchors);
            free(offsets);
            return NULL;
        }
        {
            size_t base_len = slug.len;
            int suffix = 0;
            int added = 0;
            for (;;) {
                char number[24];
                int n = 0;
                size_t start = store->len;
                if (suffix > 0) {
                    n = snprintf(number, sizeof number, "-%d", suffix);
                    if (n <= 0) n = 0;
                }
                yamd_md_buf_append(store, slug.data, base_len);
                if (n > 0) yamd_md_buf_append(store, number, (size_t)n);
                md_buf_putc(store, '\0');
                if (!store->data) break;
                added = md_anchor_set_add(seen, store, start);
                if (added > 0) {
                    offsets[i] = start;
                    break;
                }
                if (added < 0) break;
                store->len = start;
                suffix++;
            }
            if (added <= 0) {
                yamd_md_buf_free(&slug);
                free(anchors);
                free(offsets);
                return NULL;
            }
        }
        yamd_md_buf_free(&slug);
    }
    for (i = 0; i < count; i++) anchors[i] = store->data + offsets[i];
    free(offsets);
    return anchors;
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
        md_buf_put_escaped_html(out, g_anchors[*index], strlen(g_anchors[*index]));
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

/* Export mode draws formulas and diagrams as inline SVG from the same math
 * and diagram layout kernels the reading view uses. Returns 0 when the block
 * does not parse or lays out empty, in which case the caller keeps the source
 * fallback. */
static int md_export_math_svg(const yamd_md_node *node, yamd_md_buf *out) {
    yamd_math_error error;
    yamd_math_node *parsed;
    yamd_box *root;
    if (!g_export || !node) return 0;
    memset(&error, 0, sizeof error);
    parsed = yamd_math_parse(node->literal ? node->literal : "", node->literal_len, &error);
    if (!parsed) return 0;
    root = yamd_math_layout(parsed);
    yamd_math_free(parsed);
    if (!root) return 0;
    if (!root->first_child) {
        yamd_box_free(root);
        return 0;
    }
    yamd_svg_render_math(root, out, g_svg_theme);
    yamd_box_free(root);
    return 1;
}

static int md_export_diagram_svg(const yamd_md_node *node, yamd_md_buf *out) {
    yamd_diag *diag;
    yamd_box *root;
    if (!g_export || !node) return 0;
    diag = yamd_diag_parse(node->literal ? node->literal : "", node->literal_len, 0);
    if (!diag) return 0;
    root = yamd_diag_layout(diag);
    yamd_diag_free(diag);
    if (!root) return 0;
    if (!root->first_child) {
        yamd_box_free(root);
        return 0;
    }
    yamd_svg_render_diagram(root, out, g_svg_theme);
    yamd_box_free(root);
    return 1;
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
        if (g_heading_cursor < g_anchor_count && g_anchors[g_heading_cursor]) {
            yamd_md_buf_puts(out, " id=\"");
            md_buf_put_escaped_html(out, g_anchors[g_heading_cursor], strlen(g_anchors[g_heading_cursor]));
            md_buf_putc(out, '"');
        }
        g_heading_cursor++;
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
        if (!md_export_diagram_svg(node, out))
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
    case YAMD_MD_MATH_BLOCK: {
        unsigned int number = 0;
        if (g_eq_cursor < g_eq_block_count && g_eq_blocks[g_eq_cursor] == node) {
            number = g_eq_numbers[g_eq_cursor];
            g_eq_cursor++;
        }
        yamd_md_buf_puts(out, "<div class=\"math\"");
        if (number) {
            yamd_md_buf_puts(out, " id=\"eq:");
            md_buf_put_uint(out, number);
            md_buf_putc(out, '"');
        }
        md_buf_putc(out, '>');
        if (!md_export_math_svg(node, out))
            md_put_tex(out, node->literal ? node->literal : "",
                       node->literal ? node->literal_len : 0, 1, 0);
        if (number) {
            yamd_md_buf_puts(out, "<span class=\"eqno\">(");
            md_buf_put_uint(out, number);
            yamd_md_buf_puts(out, ")</span>");
        }
        yamd_md_buf_puts(out, "</div>");
        md_buf_putc(out, 10);
        break;
    }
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

static void md_render_html_impl(const yamd_md_document *doc, yamd_md_buf *out,
                                const yamd_md_html_export_options *export_opts) {
    const yamd_md_node *child;
    const yamd_md_node **headings = NULL;
    size_t heading_count = 0, heading_cap = 0;
    yamd_md_buf anchor_store;
    md_anchor_set seen;
    char **anchors = NULL;
    size_t i;
    if (!doc || !doc->root) return;
    yamd_md_settle((yamd_md_document *)doc);
    g_tagfilter = doc->options.tagfilter;
    g_export = export_opts != NULL;
    g_preserve_softbreak = export_opts ? export_opts->preserve_softbreak
                                       : doc->options.preserve_softbreak;
    g_preserve_spaces = export_opts ? export_opts->preserve_spaces
                                    : doc->options.preserve_spaces;
    g_image_url = export_opts ? export_opts->image_url : NULL;
    g_image_user = export_opts ? export_opts->image_user : NULL;
    g_svg_theme = export_opts ? export_opts->theme : NULL;
    md_collect_headings(doc->root, &headings, &heading_count, &heading_cap);
    memset(&seen, 0, sizeof seen);
    yamd_md_buf_init(&anchor_store);
    if ((doc->options.toc || export_opts) && heading_count > 0) {
        anchors = md_build_anchors(headings, heading_count, &seen, &anchor_store);
    }
    g_headings = headings;
    g_heading_count = heading_count;
    g_anchors = anchors;
    g_anchor_count = anchors ? heading_count : 0;
    g_heading_cursor = 0;
    g_eq_labels = NULL;
    g_eq_label_count = 0;
    g_eq_label_cap = 0;
    g_eq_blocks = NULL;
    g_eq_numbers = NULL;
    g_eq_block_count = 0;
    g_eq_block_cap = 0;
    g_eq_cursor = 0;
    g_eq_mode = doc->options.math_numbering;
    if (g_eq_mode != YAMD_MD_MATH_NUMBER_NONE) {
        md_number_formulas(doc->root, g_eq_mode);
        md_eq_sort_labels();
    }
    if (export_opts && export_opts->outline && heading_count > 0) {
        size_t index = 0;
        yamd_md_buf_puts(out, "<nav class=\"outline\">\n");
        md_render_toc_level(out, &index, g_headings[0]->level);
        yamd_md_buf_puts(out, "</nav>\n");
    }
    for (child = doc->root->first_child; child; child = child->next) {
        md_render_block(child, out);
    }
    md_render_footnotes(doc, out);
    free((void *)headings);
    free(anchors);
    md_anchor_set_free(&seen);
    yamd_md_buf_free(&anchor_store);
    for (i = 0; i < g_eq_label_count; i++) free(g_eq_labels[i].name);
    free(g_eq_labels);
    free((void *)g_eq_blocks);
    free(g_eq_numbers);
    g_eq_labels = NULL;
    g_eq_label_count = 0;
    g_eq_label_cap = 0;
    g_eq_blocks = NULL;
    g_eq_numbers = NULL;
    g_eq_block_count = 0;
    g_eq_block_cap = 0;
    g_eq_cursor = 0;
    g_eq_mode = YAMD_MD_MATH_NUMBER_NONE;
    g_headings = NULL;
    g_heading_count = 0;
    g_anchors = NULL;
    g_anchor_count = 0;
    g_heading_cursor = 0;
    g_preserve_softbreak = 0;
    g_preserve_spaces = 0;
}

void yamd_md_render_html(const yamd_md_document *doc, yamd_md_buf *out) {
    md_render_html_impl(doc, out, NULL);
}

void yamd_md_render_html_export(const yamd_md_document *doc, yamd_md_buf *out,
                                const yamd_md_html_export_options *options) {
    yamd_md_html_export_options defaults;
    if (!options) {
        memset(&defaults, 0, sizeof defaults);
        options = &defaults;
    }
    md_render_html_impl(doc, out, options);
}
