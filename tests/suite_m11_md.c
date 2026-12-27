/* M11 Markdown core P0 options: FR-MATH-002 math delimiters/switches,
 * FR-MD-004 soft break and consecutive-space preservation (parse vs export),
 * and the FR-WYS-018 emoji prefix lookup API. */
#include "test.h"

#include "core/md.h"

#include <string.h>

static yamd_md_document *m11_parse(const char *text, const yamd_md_options *opt) {
    if (!text) return NULL;
    return yamd_md_parse(text, strlen(text), opt);
}

static const yamd_md_node *m11_find_type(const yamd_md_node *node, yamd_md_type type) {
    const yamd_md_node *child;
    if (!node) return NULL;
    if (node->type == type) return node;
    for (child = node->first_child; child; child = child->next) {
        const yamd_md_node *hit = m11_find_type(child, type);
        if (hit) return hit;
    }
    return NULL;
}

static int m11_count_type(const yamd_md_node *node, yamd_md_type type) {
    const yamd_md_node *child;
    int count = 0;
    if (!node) return 0;
    if (node->type == type) count++;
    for (child = node->first_child; child; child = child->next) {
        count += m11_count_type(child, type);
    }
    return count;
}

static int m11_str_eq(const char *a, const char *b) {
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

static int m11_lit_eq(const yamd_md_node *node, const char *expected) {
    if (!node || !node->literal || !expected) return 0;
    if (node->literal_len != strlen(expected)) return 0;
    return memcmp(node->literal, expected, node->literal_len) == 0;
}

static int m11_buf_has(const yamd_md_buf *buf, const char *needle) {
    if (!buf || !buf->data || !needle) return 0;
    return strstr(buf->data, needle) != NULL;
}

static int m11_prefix_ci(const char *name, const char *prefix, size_t prefix_len) {
    size_t i;
    if (!name || (!prefix && prefix_len > 0)) return 0;
    for (i = 0; i < prefix_len; i++) {
        unsigned char a = (unsigned char)name[i];
        unsigned char b = (unsigned char)prefix[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b - 'A' + 'a');
        if (a == 0 || a != b) return 0;
    }
    return 1;
}

static void case_math_inline_switch(void) {
    /* FR-MATH-002 */
    yamd_md_options opt, gfm;
    yamd_md_document *doc;
    yamd_md_buf html;

    yamd_md_options_init(&opt);
    YAMD_CHECK(opt.inline_math == 0 && opt.math_paren == 0);
    YAMD_CHECK(opt.preserve_softbreak == 0 && opt.preserve_spaces == 0);
    yamd_md_options_gfm(&gfm);
    YAMD_CHECK(gfm.inline_math == 0 && gfm.math_paren == 0);
    yamd_md_options_typora(&opt);
    YAMD_CHECK(opt.math == 1 && opt.inline_math == 1);
    YAMD_CHECK(opt.math_paren == 0);
    YAMD_CHECK(opt.preserve_softbreak == 0 && opt.preserve_spaces == 0);

    opt.inline_math = 0;
    doc = m11_parse("$x$", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        const yamd_md_node *root = yamd_md_root_const(doc);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_INLINE), 0);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_BLOCK), 0);
        YAMD_CHECK(m11_lit_eq(m11_find_type(root, YAMD_MD_TEXT), "$x$"));
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>$x$</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    /* Block math stays on through `math` even when `$...$` is switched off. */
    doc = m11_parse("$$x$$", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        const yamd_md_node *root = yamd_md_root_const(doc);
        const yamd_md_node *blk = m11_find_type(root, YAMD_MD_MATH_BLOCK);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_BLOCK), 1);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_INLINE), 0);
        YAMD_CHECK(blk != NULL && blk == root->first_child);
        YAMD_CHECK(m11_lit_eq(blk, "x"));
        YAMD_CHECK(blk && blk->start == 0 && blk->end == 5 &&
                   blk->content_start >= blk->start && blk->content_end <= blk->end);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<div class=\"math\">x</div>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("$$\nx^2\n$$", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc), YAMD_MD_MATH_BLOCK), 1);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<div class=\"math\">x^2\n</div>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    opt.inline_math = 1;
    doc = m11_parse("$x$", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        const yamd_md_node *mi = m11_find_type(yamd_md_root_const(doc), YAMD_MD_MATH_INLINE);
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc), YAMD_MD_MATH_INLINE), 1);
        YAMD_CHECK(m11_lit_eq(mi, "x"));
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "",
                       "<p><span class=\"math\">x</span></p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    opt.strict = 1;
    doc = m11_parse("$x$\n\n$$x$$\n", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        const yamd_md_node *root = yamd_md_root_const(doc);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_INLINE), 0);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_BLOCK), 0);
        yamd_md_free(doc);
    }
}

static void case_math_paren_inline(void) {
    /* FR-MATH-002 */
    yamd_md_options opt;
    yamd_md_document *doc;
    yamd_md_buf html;
    static const char src_alpha[] = "\\(\\alpha+1\\)";

    yamd_md_options_typora(&opt);
    opt.math_paren = 1;
    doc = m11_parse(src_alpha, &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        const yamd_md_node *root = yamd_md_root_const(doc);
        const yamd_md_node *mi = m11_find_type(root, YAMD_MD_MATH_INLINE);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_INLINE), 1);
        YAMD_CHECK(mi != NULL && root->first_child && mi == root->first_child->first_child);
        YAMD_CHECK(m11_lit_eq(mi, "\\alpha+1"));
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "",
                       "<p><span class=\"math\">\\alpha+1</span></p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    /* math_paren controls `\(...\)` on its own, even with inline_math = 0. */
    opt.inline_math = 0;
    doc = m11_parse("a \\(\\beta\\) b", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "",
                       "<p>a <span class=\"math\">\\beta</span> b</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    opt.math_paren = 0;
    doc = m11_parse(src_alpha, &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        const yamd_md_node *root = yamd_md_root_const(doc);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_INLINE), 0);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        /* Backslash-escape rules apply as usual when math_paren is off. */
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>(\\alpha+1)</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }
}

static void case_math_paren_block(void) {
    /* FR-MATH-002 */
    yamd_md_options opt;
    yamd_md_document *doc_bracket, *doc_dollar;
    yamd_md_html_export_options eopts;
    yamd_md_buf html;

    yamd_md_options_typora(&opt);
    opt.math_paren = 1;
    doc_bracket = m11_parse("\\[x^2\\]", &opt);
    doc_dollar = m11_parse("$$x^2$$", &opt);
    YAMD_CHECK(doc_bracket != NULL && doc_dollar != NULL);
    if (doc_bracket && doc_dollar) {
        const yamd_md_node *nb = yamd_md_root_const(doc_bracket)->first_child;
        const yamd_md_node *nd = yamd_md_root_const(doc_dollar)->first_child;
        YAMD_CHECK(nb != NULL && nd != NULL);
        YAMD_CHECK(nb && nb->type == YAMD_MD_MATH_BLOCK);
        YAMD_CHECK(nb && nd && nb->type == nd->type);
        YAMD_CHECK(m11_lit_eq(nb, "x^2") && m11_lit_eq(nd, "x^2"));

        yamd_md_buf_init(&html);
        yamd_md_render_html(doc_bracket, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<div class=\"math\">x^2</div>\n");
        yamd_md_buf_free(&html);

        yamd_md_buf_init(&html);
        yamd_md_render_html(doc_dollar, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<div class=\"math\">x^2</div>\n");
        yamd_md_buf_free(&html);

        memset(&eopts, 0, sizeof eopts);
        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc_bracket, &html, &eopts);
        YAMD_CHECK(m11_buf_has(&html, "<div class=\"math\""));
        YAMD_CHECK(m11_buf_has(&html, "<svg"));
        yamd_md_buf_free(&html);

        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc_dollar, &html, &eopts);
        YAMD_CHECK(m11_buf_has(&html, "<div class=\"math\""));
        YAMD_CHECK(m11_buf_has(&html, "<svg"));
        yamd_md_buf_free(&html);
    }
    yamd_md_free(doc_bracket);
    yamd_md_free(doc_dollar);

    doc_bracket = m11_parse("\\[\nx^2\n\\]\n", &opt);
    YAMD_CHECK(doc_bracket != NULL);
    if (doc_bracket) {
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc_bracket),
                                      YAMD_MD_MATH_BLOCK), 1);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc_bracket, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<div class=\"math\">x^2\n</div>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc_bracket);
    }

    yamd_md_options_init(&opt);
    opt.math_paren = 1;
    doc_bracket = m11_parse("\\[y\\]", &opt);
    doc_dollar = m11_parse("\\(z\\)", &opt);
    YAMD_CHECK(doc_bracket != NULL && doc_dollar != NULL);
    if (doc_bracket) {
        YAMD_CHECK(m11_lit_eq(yamd_md_root_const(doc_bracket)->first_child, "y"));
        YAMD_CHECK(yamd_md_root_const(doc_bracket)->first_child &&
                   yamd_md_root_const(doc_bracket)->first_child->type ==
                       YAMD_MD_MATH_BLOCK);
    }
    if (doc_dollar) {
        const yamd_md_node *ni = m11_find_type(yamd_md_root_const(doc_dollar), YAMD_MD_MATH_INLINE);
        YAMD_CHECK(ni != NULL && m11_lit_eq(ni, "z"));
        YAMD_CHECK(yamd_md_root_const(doc_dollar)->first_child &&
                   yamd_md_root_const(doc_dollar)->first_child->type == YAMD_MD_PARAGRAPH);
    }
    yamd_md_free(doc_bracket);
    yamd_md_free(doc_dollar);

    yamd_md_options_typora(&opt);
    doc_bracket = m11_parse("\\[x^2\\]", &opt);
    YAMD_CHECK(doc_bracket != NULL);
    if (doc_bracket) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc_bracket, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>[x^2]</p>\n");
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc_bracket),
                                      YAMD_MD_MATH_BLOCK), 0);
        yamd_md_buf_free(&html);
        yamd_md_free(doc_bracket);
    }

    opt.math_paren = 1;
    doc_bracket = m11_parse("\\[unclosed", &opt);
    YAMD_CHECK(doc_bracket != NULL);
    if (doc_bracket) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc_bracket, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>[unclosed</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc_bracket);
    }
}

static void case_math_paren_boundaries(void) {
    /* FR-MATH-002 */
    yamd_md_options opt;
    yamd_md_document *doc;
    yamd_md_buf html;
    static const char triple_src[] = "\\\\\\(x\\)";

    yamd_md_options_typora(&opt);
    opt.math_paren = 1;

    doc = m11_parse("\\(x+1", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc), YAMD_MD_MATH_INLINE), 0);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>(x+1</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("\\(", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc), YAMD_MD_MATH_INLINE), 0);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>(</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("`\\(`", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        const yamd_md_node *root = yamd_md_root_const(doc);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_INLINE), 0);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_CODE), 1);
        YAMD_CHECK(m11_lit_eq(m11_find_type(root, YAMD_MD_CODE), "\\("));
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p><code>\\(</code></p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("\\\\(", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        const yamd_md_node *root = yamd_md_root_const(doc);
        YAMD_CHECK_INT(m11_count_type(root, YAMD_MD_MATH_INLINE), 0);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>\\(</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    /* Odd backslash run: the last `\` opens the math after an escaped `\\`. */
    YAMD_CHECK_INT(sizeof triple_src - 1, 7);
    doc = m11_parse(triple_src, &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "",
                       "<p>\\<span class=\"math\">x</span></p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("\\(\\)", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc), YAMD_MD_MATH_INLINE), 0);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>()</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("\\(a\\)b\\)", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "",
                       "<p><span class=\"math\">a</span>b)</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }
}

static void case_softbreak_render_html(void) {
    /* FR-MD-004 */
    yamd_md_options opt;
    yamd_md_document *doc;
    yamd_md_buf html;

    yamd_md_options_typora(&opt);
    doc = m11_parse("a\nb\nc\n", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc), YAMD_MD_SOFTBREAK), 2);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a\nb\nc</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    opt.preserve_softbreak = 1;
    doc = m11_parse("a\nb\nc\n", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        /* Parsing still produces ordinary softbreak nodes; rendering decides. */
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc), YAMD_MD_SOFTBREAK), 2);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a<br>\nb<br>\nc</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("a  \nb\n", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK_INT(m11_count_type(yamd_md_root_const(doc), YAMD_MD_LINEBREAK), 1);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a<br />\nb</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    opt.preserve_softbreak = 0;
    doc = m11_parse("a  \nb\n", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a<br />\nb</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }
}

static void case_softbreak_export_independent(void) {
    /* FR-MD-004 */
    yamd_md_options opt;
    yamd_md_html_export_options ropts;
    yamd_md_document *doc;
    yamd_md_buf html;
    static const char src[] = "a  b\nc  d\n";

    yamd_md_options_typora(&opt);
    opt.preserve_softbreak = 1;
    opt.preserve_spaces = 1;
    doc = m11_parse(src, &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        memset(&ropts, 0, sizeof ropts);
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a &nbsp;b<br>\nc &nbsp;d</p>\n");
        yamd_md_buf_free(&html);

        /* Export ignores the document's parse-side preserve flags. */
        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc, &html, &ropts);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a  b\nc  d</p>\n");
        yamd_md_buf_free(&html);

        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc, &html, NULL);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a  b\nc  d</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    opt.preserve_softbreak = 0;
    opt.preserve_spaces = 0;
    doc = m11_parse(src, &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        ropts.preserve_softbreak = 1;
        ropts.preserve_spaces = 1;
        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc, &html, &ropts);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a &nbsp;b<br>\nc &nbsp;d</p>\n");
        yamd_md_buf_free(&html);

        ropts.preserve_spaces = 0;
        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc, &html, &ropts);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a  b<br>\nc  d</p>\n");
        yamd_md_buf_free(&html);

        ropts.preserve_softbreak = 0;
        ropts.preserve_spaces = 1;
        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc, &html, &ropts);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a &nbsp;b\nc &nbsp;d</p>\n");
        yamd_md_buf_free(&html);

        /* Non-export path still reads only doc->options afterwards. */
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a  b\nc  d</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("x  \ny\n", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        memset(&ropts, 0, sizeof ropts);
        ropts.preserve_softbreak = 1;
        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc, &html, &ropts);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>x<br />\ny</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }
}

static void case_preserve_spaces(void) {
    /* FR-MD-004 */
    yamd_md_options opt;
    yamd_md_html_export_options ropts;
    yamd_md_document *doc;
    yamd_md_buf html;
    static const char src[] = "a  b    c & x < 1\n";

    yamd_md_options_typora(&opt);
    doc = m11_parse(src, &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a  b    c &amp; x &lt; 1</p>\n");
        yamd_md_buf_free(&html);

        memset(&ropts, 0, sizeof ropts);
        ropts.preserve_spaces = 1;
        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc, &html, &ropts);
        YAMD_CHECK_STR(html.data ? html.data : "",
                       "<p>a &nbsp;b &nbsp; &nbsp;c &amp; x &lt; 1</p>\n");
        YAMD_CHECK_FALSE(m11_buf_has(&html, "&amp;nbsp;"));
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    opt.preserve_spaces = 1;
    doc = m11_parse(src, &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "",
                       "<p>a &nbsp;b &nbsp; &nbsp;c &amp; x &lt; 1</p>\n");
        YAMD_CHECK_FALSE(m11_buf_has(&html, "&amp;nbsp;"));
        yamd_md_buf_free(&html);

        memset(&ropts, 0, sizeof ropts);
        yamd_md_buf_init(&html);
        yamd_md_render_html_export(doc, &html, &ropts);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a  b    c &amp; x &lt; 1</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("中文  空格", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>中文 &nbsp;空格</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("a b", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>a b</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("**a  b**", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p><strong>a &nbsp;b</strong></p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("`a  b`", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p><code>a  b</code></p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    doc = m11_parse("```\na  b\n```\n", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<pre><code>a  b\n</code></pre>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }

    opt.preserve_spaces = 0;
    doc = m11_parse("中文  空格", &opt);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        yamd_md_buf_init(&html);
        yamd_md_render_html(doc, &html);
        YAMD_CHECK_STR(html.data ? html.data : "", "<p>中文  空格</p>\n");
        yamd_md_buf_free(&html);
        yamd_md_free(doc);
    }
}

static void case_emoji_prefix_api(void) {
    /* FR-WYS-018 */
    const char *all_names[64] = {0};
    const char *all_utf8[64] = {0};
    const char *up_names[64] = {0};
    const char *up_utf8[64] = {0};
    const char *page_names[8] = {0};
    const char *page_utf8[8] = {0};
    const char *exact_names[4] = {0};
    const char *exact_utf8[4] = {0};
    int total_sm, n_all, n_up, i, smile_idx = -1;

    total_sm = yamd_md_emoji_count_prefix("sm", 2);
    YAMD_CHECK(total_sm > 5 && total_sm < 64);
    n_all = yamd_md_emoji_prefix("sm", 2, 0, all_names, all_utf8, 64);
    YAMD_CHECK_INT(n_all, total_sm);
    for (i = 0; i < n_all && i < 64; i++) {
        YAMD_CHECK(m11_prefix_ci(all_names[i], "sm", 2));
        YAMD_CHECK(all_utf8[i] != NULL && all_utf8[i][0] != '\0');
        if (m11_str_eq(all_names[i], "smile")) smile_idx = i;
    }
    YAMD_CHECK(smile_idx >= 0);

    n_up = yamd_md_emoji_prefix("SM", 2, 0, up_names, up_utf8, 64);
    YAMD_CHECK_INT(n_up, n_all);
    for (i = 0; i < n_up && i < 64; i++) {
        YAMD_CHECK(m11_str_eq(up_names[i], all_names[i]));
        YAMD_CHECK(m11_str_eq(up_utf8[i], all_utf8[i]));
    }

    /* Pagination skips exactly `start_index` matching entries. */
    if (n_all >= 3 && n_all <= 64) {
        int np = yamd_md_emoji_prefix("sm", 2, 1, page_names, page_utf8, 2);
        YAMD_CHECK_INT(np, 2);
        YAMD_CHECK(m11_str_eq(page_names[0], all_names[1]));
        YAMD_CHECK(m11_str_eq(page_names[1], all_names[2]));
    }
    {
        int np = yamd_md_emoji_prefix("sm", 2, -3, page_names, page_utf8, 2);
        YAMD_CHECK_INT(np, 2);
        YAMD_CHECK(m11_str_eq(page_names[0], all_names[0]));
    }
    YAMD_CHECK_INT(yamd_md_emoji_prefix("sm", 2, total_sm, page_names, page_utf8, 8), 0);
    YAMD_CHECK_INT(yamd_md_emoji_prefix("sm", 2, total_sm + 10, page_names, page_utf8, 8), 0);

    /* Exact name itself is the lexicographically first match for its prefix. */
    YAMD_CHECK(yamd_md_emoji_count_prefix("smile", 5) >= 1);
    {
        int nx = yamd_md_emoji_prefix("smile", 5, 0, exact_names, exact_utf8, 4);
        YAMD_CHECK(nx >= 1);
        YAMD_CHECK(m11_str_eq(exact_names[0], "smile"));
        YAMD_CHECK(exact_utf8[0] != NULL && exact_utf8[0][0] != '\0');
    }

    /* Empty prefix starts from the beginning of the sorted table. */
    {
        int ne = yamd_md_emoji_prefix("", 0, 0, all_names, all_utf8, 5);
        int nn = yamd_md_emoji_prefix(NULL, 0, 0, page_names, page_utf8, 5);
        int ns = yamd_md_emoji_prefix(NULL, 0, 2, up_names, up_utf8, 3);
        YAMD_CHECK_INT(ne, 5);
        YAMD_CHECK_INT(nn, 5);
        YAMD_CHECK_INT(ns, 3);
        for (i = 0; i < ne && i < 5; i++) {
            YAMD_CHECK(all_names[i] != NULL && all_names[i][0] != '\0');
            YAMD_CHECK(all_utf8[i] != NULL && all_utf8[i][0] != '\0');
            if (i > 0) {
                YAMD_CHECK(all_names[i - 1] != NULL && all_names[i] != NULL &&
                           strcmp(all_names[i - 1], all_names[i]) < 0);
            }
        }
        for (i = 0; i < nn && i < 5; i++) {
            YAMD_CHECK(m11_str_eq(all_names[i], page_names[i]));
        }
        for (i = 0; i < ns && i < 3; i++) {
            YAMD_CHECK(m11_str_eq(up_names[i], all_names[i + 2]));
            YAMD_CHECK(m11_str_eq(up_utf8[i], all_utf8[i + 2]));
        }
        YAMD_CHECK(yamd_md_emoji_count_prefix(NULL, 0) >= ne);
    }

    /* Invalid arguments are rejected without touching output arrays. */
    {
        const char *sentinel = "sentinel";
        page_names[0] = sentinel;
        page_utf8[0] = sentinel;
        YAMD_CHECK_INT(yamd_md_emoji_prefix("sm", 2, 0, page_names, page_utf8, 0), 0);
        YAMD_CHECK_INT(yamd_md_emoji_prefix("sm", 2, 0, page_names, page_utf8, -1), 0);
        YAMD_CHECK_INT(yamd_md_emoji_prefix("sm", 2, 0, NULL, page_utf8, 4), 0);
        YAMD_CHECK_INT(yamd_md_emoji_prefix("sm", 2, 0, page_names, NULL, 4), 0);
        YAMD_CHECK_INT(yamd_md_emoji_prefix(NULL, 2, 0, page_names, page_utf8, 4), 0);
        YAMD_CHECK_INT(yamd_md_emoji_count_prefix(NULL, 2), 0);
        YAMD_CHECK_INT(yamd_md_emoji_count_prefix("zzz_no_such_emoji", 17), 0);
        YAMD_CHECK(page_names[0] == sentinel && page_utf8[0] == sentinel);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-M11M-001", "行内公式开关：inline_math=0 时 $x$ 为文本且 $$x$$ 块仍解析，inline_math=1 恢复，strict 关闭两者", 2,
      case_math_inline_switch },
    { "TC-M11M-002", "\\(...\\) 行内公式：math_paren=1 解析且 literal 为 TeX，关闭时按反斜杠转义保留字面文本", 2,
      case_math_paren_inline },
    { "TC-M11M-003", "\\[...\\] 块级公式：与单行 $$x^2$$ 同为 math_block，导出含 SVG，关闭或非独立行保持普通文本", 2,
      case_math_paren_block },
    { "TC-M11M-004", "反斜杠数学边界：未闭合 \\(、行内代码、双反斜杠奇偶、空内容与转义定界符不误判", 2,
      case_math_paren_boundaries },
    { "TC-M11M-005", "软换行解析视图渲染：preserve_softbreak 开输出连续 <br>、关逐字节默认、硬换行恒为 <br />", 2,
      case_softbreak_render_html },
    { "TC-M11M-006", "软换行与空格导出独立性：export options 与解析选项互不覆盖，NULL 导出选项默认关闭", 2,
      case_softbreak_export_independent },
    { "TC-M11M-007", "连续空格保留：多空格与中文空格不折叠且 & 不二次转义，代码 span/pre 与单空格不受影响", 2,
      case_preserve_spaces },
    { "TC-M11M-008", "Emoji 前缀检索：sm/SM 查到 smile、分页 start_index、空前缀、计数辅助与非法参数边界", 2,
      case_emoji_prefix_api }
};

const yamd_test_suite yamd_suite_m11_md = {
    "m11_md", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
